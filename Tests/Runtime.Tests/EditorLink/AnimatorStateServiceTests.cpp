#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Asset/AnimatorControllerFile.h"
#include "Asset/AssetGuid.h"
#include "EditorLink/AnimatorStateService.h"
#include "EditorLink/Protocol/Messages.h"
#include "Scene/Animation/AnimatorControl.h"
#include "Scene/AnimatorControllerTestHelpers.h"
#include "Scene/PlayController.h"
#include "Scene/SceneHolder.h"

namespace
{
    using namespace SDEngine;
    using namespace SDEngine::Scene;
    using namespace SDEngine::Tests::AnimatorTesting;
    using SDEngine::EditorLink::AnimatorStateChanged;
    using SDEngine::EditorLink::AnimatorStateService;
    using SDEngine::EditorLink::Envelope;
    using SDEngine::EditorLink::MakeEnvelope;
    using SDEngine::EditorLink::ReadMessage;
    using SDEngine::EditorLink::SetAnimatorParameter;
    using SDEngine::EditorLink::SubscribeAnimatorState;
    using SDEngine::Tests::TestGuid;

    const AssetRef MISSING_REF{TestGuid(999), 9100000};
    constexpr float STEP = 0.1f;
    constexpr double TOLERANCE = 0.0001;

    Asset::AnimatorControllerDesc MakeWalkWithIds()
    {
        Asset::AnimatorControllerDesc desc = MakeWalkController();
        desc.ids = {.states = {101, 102}, .any_state_transitions = {}, .state_transitions = {{201}, {202}}};
        return desc;
    }

    // Float、Int、Bool、Trigger が 1 つずつ。状態は 1 つで、遷移は無い（Trigger が使われずに残る）。
    Asset::AnimatorControllerDesc MakeFourParameterController()
    {
        using Type = Asset::AnimatorParameterType;
        Asset::AnimatorControllerDesc desc;
        desc.parameters = {{.name = "Speed", .type = Type::Float, .default_float = 0.5f},
                           {.name = "Count", .type = Type::Int, .default_int = 2},
                           {.name = "Walk", .type = Type::Bool},
                           {.name = "Jump", .type = Type::Trigger}};
        desc.states.push_back({.name = "Idle"});
        desc.default_state = 0;
        desc.ids = {.states = {101}, .any_state_transitions = {}, .state_transitions = {{}}};
        return desc;
    }

    std::string GuidText(uint32_t number)
    {
        return TestGuid(number).ToString();
    }

    // 本番と同じ順（メッセージ、システムの更新、Update）に動かす。モデルのノードは作らない。
    struct StateFixture
    {
        ControllerProvider controllers;
        SceneHolder holder{std::make_unique<SDEngine::Scene::Scene>()};
        PlayController play;
        std::vector<Envelope> sent;
        AnimatorStateService service{[this](const Envelope& envelope) { this->sent.push_back(envelope); }, this->holder,
                                     this->play};
        Entity root;
        AnimatorStateService::Clock::time_point now{};

        explicit StateFixture(Asset::AnimatorControllerDesc desc = MakeWalkWithIds())
            : root(*holder.Get().CreateEntity(TestGuid(1)))
        {
            this->controllers.Replace(CONTROLLER_REF, std::move(desc));
            SetAnimationProvider(&this->controllers);
            this->root.Add(Transform{});
            this->root.Add(EntityInfo{.name = "Character"});
            this->root.Add(Animator{.controller = CONTROLLER_REF});
        }

        ~StateFixture()
        {
            SetAnimationProvider(nullptr);
        }

        StateFixture(const StateFixture&) = delete;
        StateFixture& operator=(const StateFixture&) = delete;

        // 時刻だけを進めて、Update を呼ぶ。
        void Tick(float seconds)
        {
            this->now += std::chrono::duration_cast<AnimatorStateService::Clock::duration>(
                std::chrono::duration<double>(seconds));
            this->service.Update(this->now);
        }

        // 再生中の 1 フレーム。
        void Step(float seconds = STEP)
        {
            RunAnimator(this->holder.Get(), 1, seconds);
            this->Tick(seconds);
        }

        void Subscribe(const std::string& entity)
        {
            REQUIRE(this->service.HandleMessage(MakeEnvelope(SubscribeAnimatorState{.entity = entity})));
        }

        void Write(const std::string& name, nlohmann::json value)
        {
            REQUIRE(this->service.HandleMessage(
                MakeEnvelope(SetAnimatorParameter{.entity = GuidText(1), .name = name, .value = std::move(value)})));
        }

        [[nodiscard]] std::vector<AnimatorStateChanged> States() const
        {
            std::vector<AnimatorStateChanged> states;
            for (const Envelope& envelope : this->sent)
            {
                auto message = ReadMessage<AnimatorStateChanged>(envelope);
                REQUIRE(message.has_value());
                states.push_back(std::move(*message));
            }
            return states;
        }

        [[nodiscard]] AnimatorStateChanged Last() const
        {
            REQUIRE_FALSE(this->sent.empty());
            return this->States().back();
        }

        AnimatorControl Control()
        {
            return AnimatorControl(this->holder.Get(), this->root);
        }

        [[nodiscard]] const AnimatorStateMachine& Machine()
        {
            return this->root.Get<AnimatorControllerPlayback>().machine;
        }
    };

    void CheckIsEmptyState(const AnimatorStateChanged& state, const std::string& entity)
    {
        CHECK(state.entity == entity);
        CHECK(state.controller.empty());
        CHECK(state.current_state == 0);
        CHECK(state.next_state == 0);
        CHECK(state.transition == 0);
        CHECK(state.parameters.empty());
    }
}

TEST_CASE("animator state: sends the computed state")
{
    StateFixture f;
    f.Subscribe(GuidText(1));
    f.play.SetState(PlayState::Playing);
    f.Step();
    CHECK(f.Last().current_state == 101);
    CHECK(f.Last().controller == Asset::AssetGuid(CONTROLLER_REF.guid).ToString());
    f.Control().SetBool("Walk", true);

    int transition_count = 0;
    for (int i = 0; i < 2; ++i)
    {
        const size_t before = f.sent.size();
        f.Step();
        REQUIRE(f.sent.size() == before + 1);
        const AnimatorStateChanged state = f.Last();
        const AnimatorStateMachineOutput& output = f.Machine().GetOutput();
        CHECK(state.entity == GuidText(1));
        CHECK(state.current_state == 101 + output.current.state);
        CHECK(state.current_progress == doctest::Approx(output.current.progress).epsilon(TOLERANCE));
        CHECK(state.weight == doctest::Approx(output.weight).epsilon(TOLERANCE));
        if (output.next)
        {
            ++transition_count;
            CHECK(state.next_state == 102);
            CHECK(state.next_progress == doctest::Approx(output.next->progress).epsilon(TOLERANCE));
            CHECK(state.transition == 201);
        }
    }
    CHECK(transition_count > 0);
}

TEST_CASE("animator state: sends parameter values")
{
    StateFixture f(MakeFourParameterController());
    f.Subscribe(GuidText(1));
    f.play.SetState(PlayState::Playing);
    f.Step();
    f.Control().SetFloat("Speed", 1.5f);
    f.Control().SetInteger("Count", 7);
    f.Control().SetBool("Walk", true);
    f.Control().SetTrigger("Jump");
    f.Step();

    const AnimatorStateChanged state = f.Last();
    const auto values = f.Machine().GetParameters();
    REQUIRE(state.parameters.size() == 4);
    REQUIRE(values.size() == 4);
    CHECK(state.parameters[0].name == "Speed");
    CHECK(state.parameters[0].value.is_number_float());
    CHECK(state.parameters[0].value.get<float>() == values[0].float_value);
    CHECK(values[0].float_value == 1.5f);
    CHECK(state.parameters[1].name == "Count");
    CHECK(state.parameters[1].value.is_number_integer());
    CHECK(state.parameters[1].value.get<int32_t>() == values[1].int_value);
    CHECK(values[1].int_value == 7);
    CHECK(state.parameters[2].name == "Walk");
    CHECK(state.parameters[2].value == nlohmann::json(true));
    CHECK(values[2].bool_value);
    CHECK(state.parameters[3].name == "Jump");
    CHECK(state.parameters[3].value == nlohmann::json(true));
    CHECK(values[3].bool_value);
}

TEST_CASE("animator state: parameters are sent and written when only an upper layer has states")
{
    Asset::AnimatorControllerDesc desc = MakeFourParameterController();
    Asset::AnimatorLayerDesc upper{.name = "Upper", .weight = 1.0f};
    upper.states = std::move(desc.states);
    upper.default_state = 0;
    upper.ids = std::move(desc.ids);
    desc.states.clear();
    desc.default_state = -1;
    desc.ids = {};
    desc.upper_layers.push_back(std::move(upper));
    StateFixture f(std::move(desc));
    f.Subscribe(GuidText(1));
    f.play.SetState(PlayState::Playing);
    f.Step();
    CHECK(f.Last().controller == Asset::AssetGuid(CONTROLLER_REF.guid).ToString());
    CHECK(f.Last().current_state == 0);
    REQUIRE(f.Last().parameters.size() == 4);
    CHECK(f.Last().parameters[0].value.get<float>() == 0.5f);

    f.Write("Speed", 1.5);
    f.Step();
    CHECK(f.Machine().GetParameters()[0].float_value == 1.5f);
    REQUIRE(f.Last().parameters.size() == 4);
    CHECK(f.Last().parameters[0].value.get<float>() == 1.5f);
}

TEST_CASE("animator state: names with invalid UTF-8 are sent as replacement characters")
{
    const auto loaded = Asset::LoadAnimatorController("%YAML 1.1\n"
                                                      "%TAG !u! tag:unity3d.com,2011:\n"
                                                      "--- !u!91 &9100000\n"
                                                      "AnimatorController:\n"
                                                      "  m_Name: C\xFF\n"
                                                      "  m_AnimatorParameters:\n"
                                                      "  - m_Name: P\xFF\n"
                                                      "    m_Type: 1\n"
                                                      "  m_AnimatorLayers:\n"
                                                      "  - m_Name: L\xFF\n"
                                                      "    m_StateMachine: {fileID: 1}\n"
                                                      "--- !u!1107 &1\n"
                                                      "AnimatorStateMachine:\n"
                                                      "  m_ChildStates:\n"
                                                      "  - m_State: {fileID: 101}\n"
                                                      "  m_DefaultState: {fileID: 101}\n"
                                                      "--- !u!1102 &101\n"
                                                      "AnimatorState:\n"
                                                      "  m_Name: S\xFF\n");
    REQUIRE(loaded.has_value());
    StateFixture fixture(loaded->desc);
    fixture.play.SetState(PlayState::Playing);
    fixture.Subscribe(GuidText(1));
    fixture.Step();

    REQUIRE(fixture.sent.size() == 1);
    std::string text;
    REQUIRE_NOTHROW(text = fixture.sent.front().ToJson());
    const auto received = Envelope::Parse(text);
    REQUIRE(received.has_value());
    const auto message = ReadMessage<AnimatorStateChanged>(*received);
    REQUIRE(message.has_value());
    CHECK(message->current_state == 101);
    REQUIRE(message->parameters.size() == 1);
    CHECK(message->parameters.front().name == "P\uFFFD");
}

TEST_CASE("animator state: nothing is sent without a subscription")
{
    StateFixture f;
    f.play.SetState(PlayState::Playing);
    for (int i = 0; i < 10; ++i)
    {
        f.Step();
    }
    CHECK(f.sent.empty());

    f.Subscribe(GuidText(1));
    for (int i = 0; i < 10; ++i)
    {
        f.Step();
    }
    const size_t subscribed = f.sent.size();
    CHECK(subscribed >= 1);

    f.Subscribe("");
    for (int i = 0; i < 10; ++i)
    {
        f.Step();
    }
    CHECK(f.sent.size() == subscribed);
}

TEST_CASE("animator state: nothing is sent while stopped")
{
    StateFixture f;
    f.Subscribe(GuidText(1));
    for (int i = 0; i < 10; ++i)
    {
        f.Tick(STEP);
    }
    CHECK(f.sent.empty());

    f.play.SetState(PlayState::Playing);
    f.Step();
    REQUIRE(f.sent.size() == 1);
    f.play.SetState(PlayState::Stopped);
    for (int i = 0; i < 10; ++i)
    {
        f.Tick(STEP);
    }
    CHECK(f.sent.size() == 1);

    // 値は前の再生の終わりと同じ。停止で忘れているので、もう 1 回送る。
    f.play.SetState(PlayState::Playing);
    f.Tick(STEP);
    f.Tick(STEP);
    REQUIRE(f.sent.size() == 2);
    CHECK(f.States()[0] == f.States()[1]);
}

TEST_CASE("animator state: sends ten times a second at most")
{
    StateFixture f;
    f.Subscribe(GuidText(1));
    f.play.SetState(PlayState::Playing);
    for (int i = 0; i < 60; ++i)
    {
        f.Step(FRAME);
    }
    CHECK(f.sent.size() >= 10);
    CHECK(f.sent.size() <= 11);
}

TEST_CASE("animator state: an entity without an animator sends one empty state")
{
    StateFixture f;
    Entity cube = *f.holder.Get().CreateEntity(TestGuid(2));
    cube.Add(Transform{});
    f.play.SetState(PlayState::Playing);

    f.Subscribe(GuidText(2));
    for (int i = 0; i < 10; ++i)
    {
        f.Step();
    }
    REQUIRE(f.sent.size() == 1);
    CheckIsEmptyState(f.Last(), GuidText(2));

    f.Subscribe(GuidText(77));
    for (int i = 0; i < 10; ++i)
    {
        f.Step();
    }
    REQUIRE(f.sent.size() == 2);
    CheckIsEmptyState(f.Last(), GuidText(77));
}

TEST_CASE("animator state: an unreadable controller sends one empty state")
{
    StateFixture f;
    AnimationLog log;
    f.Subscribe(GuidText(1));
    f.play.SetState(PlayState::Playing);
    f.Step();
    f.Control().SetBool("Walk", true);
    for (int i = 0; i < 10; ++i)
    {
        f.Step();
    }
    REQUIRE(f.Last().current_state == 102);

    // 状態が無く、パラメータの数が前と違う Controller。
    using Type = Asset::AnimatorParameterType;
    Asset::AnimatorControllerDesc broken;
    broken.parameters = {
        {.name = "A", .type = Type::Float}, {.name = "B", .type = Type::Float}, {.name = "Walk", .type = Type::Bool}};
    f.controllers.Replace(CONTROLLER_REF, broken);
    f.sent.clear();
    log.warnings.clear();
    for (int i = 0; i < 10; ++i)
    {
        f.Step();
        f.Write("Walk", true);
    }
    REQUIRE(f.sent.size() == 1);
    CheckIsEmptyState(f.Last(), GuidText(1));

    f.root.Get<Animator>().controller = MISSING_REF;
    for (int i = 0; i < 10; ++i)
    {
        f.Step();
        f.Write("Walk", true);
    }
    CHECK(f.sent.size() == 1);
    CHECK(log.warnings.empty());

    f.controllers.Replace(CONTROLLER_REF, MakeWalkWithIds());
    f.root.Get<Animator>().controller = CONTROLLER_REF;
    f.Step();
    f.Step();
    CHECK(f.Last().current_state == 101);
    CHECK(f.Last().parameters.size() == 1);

    // まだ 1 回も結び付いていない再生。
    Entity unbound = *f.holder.Get().CreateEntity(TestGuid(3));
    unbound.Add(Transform{});
    unbound.Add(AnimatorControllerPlayback{});
    f.sent.clear();
    f.Subscribe(GuidText(3));
    for (int i = 0; i < 10; ++i)
    {
        f.Step();
    }
    REQUIRE(f.sent.size() == 1);
    CheckIsEmptyState(f.Last(), GuidText(3));
}

TEST_CASE("animator state: a new subscription always sends once")
{
    constexpr float SHORT = 0.01f;
    StateFixture f;
    Entity cube = *f.holder.Get().CreateEntity(TestGuid(2));
    cube.Add(Transform{});
    f.play.SetState(PlayState::Playing);
    f.Step();
    f.play.SetState(PlayState::Paused);
    const std::string a = GuidText(1);
    const std::string b = GuidText(2);

    std::vector<std::string> expected;
    for (const std::string& entity : {a, b, a, std::string(), a, a})
    {
        f.Subscribe(entity);
        f.Tick(SHORT);
        if (!entity.empty())
        {
            expected.push_back(entity);
        }
        // 購読の次の Update で送っている。
        REQUIRE(f.sent.size() == expected.size());
    }
    f.Tick(SHORT);
    f.Tick(STEP);

    std::vector<std::string> entities;
    for (const AnimatorStateChanged& state : f.States())
    {
        entities.push_back(state.entity);
    }
    CHECK(entities == expected);
    CHECK(expected == std::vector<std::string>{a, b, a, a, a});
}

TEST_CASE("animator state: an interrupting transition has its own id")
{
    constexpr float SHORT = 0.05f;
    Asset::AnimatorControllerDesc desc = MakeInterruptController();
    desc.ids = {.states = {101, 102, 103}, .any_state_transitions = {}, .state_transitions = {{201, 202}, {}, {}}};
    StateFixture f(std::move(desc));
    f.Subscribe(GuidText(1));
    f.play.SetState(PlayState::Playing);
    f.Step();
    // 下の遷移（Idle → Walk）で始め、上の遷移（Idle → FastIdle）が割り込む。
    f.Control().SetBool("Walk", true);
    f.Step(SHORT);
    f.Step(SHORT);
    REQUIRE(f.Last().transition == 202);
    REQUIRE(f.Last().next_state == 102);

    f.Control().SetBool("Fast", true);
    f.Step(SHORT);
    f.Step(SHORT);
    CHECK(f.Last().transition == 201);
    CHECK(f.Last().next_state == 103);
}

TEST_CASE("animator state: a cross fade has no transition id")
{
    StateFixture f;
    f.Subscribe(GuidText(1));
    f.play.SetState(PlayState::Playing);
    f.Step();
    f.Control().CrossFade("Walk", 0.5f);
    f.Step();

    REQUIRE(f.Machine().GetOutput().next.has_value());
    CHECK(f.Last().current_state == 101);
    CHECK(f.Last().next_state == 102);
    CHECK(f.Last().transition == 0);
}

TEST_CASE("animator state: a parameter is written only while playing")
{
    StateFixture f(MakeFourParameterController());
    f.play.SetState(PlayState::Playing);
    f.Step();
    const auto values = [&f] { return f.Machine().GetParameters(); };

    CHECK_FALSE(f.service.HandleMessage(MakeEnvelope(SDEngine::EditorLink::StopAudioPreview{})));

    f.Write("Speed", 1.5);
    f.Write("Count", 7);
    f.Write("Walk", true);
    f.Write("Jump", true);
    CHECK(values()[0].float_value == 1.5f);
    CHECK(values()[1].int_value == 7);
    CHECK(values()[2].bool_value);
    CHECK(values()[3].bool_value);
    f.Write("Jump", false);
    CHECK_FALSE(values()[3].bool_value);

    // 種類に合わない値と、無い名前。
    f.Write("Speed", true);
    f.Write("Count", "x");
    f.Write("Walk", 1);
    f.Write("Jump", 1);
    f.Write("Missing", 1);
    // Int は、整数の形で int32_t に入るものだけ。
    f.Write("Count", 2.0);
    f.Write("Count", 2.7);
    f.Write("Count", 3000000000LL);
    f.Write("Count", nullptr);
    CHECK(values()[0].float_value == 1.5f);
    CHECK(values()[1].int_value == 7);
    CHECK(values()[2].bool_value);
    CHECK_FALSE(values()[3].bool_value);

    // Float は、整数の形でもよい。有限でないものは捨てる。
    f.Write("Speed", 2);
    CHECK(values()[0].float_value == 2.0f);
    f.Write("Speed", 1e300);
    f.Write("Speed", nullptr);
    CHECK(values()[0].float_value == 2.0f);

    f.play.SetState(PlayState::Stopped);
    f.Write("Count", 9);
    f.Write("Walk", false);
    CHECK(values()[1].int_value == 7);
    CHECK(values()[2].bool_value);
}
