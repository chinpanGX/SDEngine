#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "AnimatorControllerTestHelpers.h"
#include "Common/AllocationCounter.h"
#include "Scene/Animation/AnimatorControl.h"

namespace
{
    using namespace SDEngine;
    using namespace SDEngine::Scene;
    using namespace SDEngine::Tests::AnimatorTesting;
    using SDEngine::Tests::TestGuid;

    const AssetRef OTHER_REF{TestGuid(904), 9100000};
    const AssetRef MISSING_REF{TestGuid(999), 9100000};
    const AssetRef LONG_CLIP_REF{TestGuid(905), 0};
    constexpr float STEP = 0.1f;
    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
    constexpr float POSITIVE_INFINITY = std::numeric_limits<float>::infinity();

    using Request = std::function<void(AnimatorControl)>;

    // 状態は Idle（0）、Walk（1）、Run（2）。Motion は空なので、どの状態も 1 周が 1 秒。
    Asset::AnimatorControllerDesc MakeControlController()
    {
        using Type = Asset::AnimatorParameterType;
        Asset::AnimatorControllerDesc desc;
        desc.parameters = {{.name = "Go", .type = Type::Bool},
                           {.name = "Speed", .type = Type::Float, .default_float = 0.5f},
                           {.name = "Count", .type = Type::Int, .default_int = 2},
                           {.name = "Jump", .type = Type::Trigger}};
        desc.states.push_back({.name = "Idle", .transitions = {MakeBoolTransition(1, 0, true, 0.5f)}});
        desc.states.push_back({.name = "Walk"});
        desc.states.push_back({.name = "Run"});
        desc.default_state = 0;
        return desc;
    }

    struct ControlFixture
    {
        ControllerProvider controllers;
        SDEngine::Scene::Scene scene;
        Entity root;
        AnimationLog log;

        explicit ControlFixture(Asset::AnimatorControllerDesc desc = MakeControlController())
            : root(*scene.CreateEntity(TestGuid(1)))
        {
            this->controllers.Replace(OTHER_REF, desc);
            this->controllers.Replace(CONTROLLER_REF, std::move(desc));
            SetAnimationProvider(&this->controllers);
            this->root.Add(Transform{});
            this->root.Add(EntityInfo{.name = "Character"});
            this->root.Add(Animator{.controller = CONTROLLER_REF});
        }

        ~ControlFixture()
        {
            SetAnimationProvider(nullptr);
        }

        AnimatorControl Control()
        {
            return AnimatorControl(this->scene, this->root);
        }

        void Update(int frames, float delta = STEP)
        {
            RunAnimator(this->scene, frames, delta);
        }

        void SetController(const AssetRef& ref)
        {
            this->root.Get<Animator>().controller = ref;
        }

        void SetActive(bool is_active)
        {
            this->root.Get<EntityInfo>().is_active = is_active;
        }

        // Go で始めた遷移の割合を 0.4 にする。
        void StartGoTransition()
        {
            this->Control().SetBool("Go", true);
            this->Update(3);
            this->Check("Idle", 0.3, "Walk", 0.2, 0.4);
        }

        const AnimatorStateMachineOutput& Output()
        {
            return this->root.Read<AnimatorControllerPlayback>().machine.GetOutput();
        }

        // next_state が空なら、遷移の途中でないことを見る。
        void Check(std::string_view state, double progress, std::string_view next_state = {},
                   double next_progress = 0.0, double weight = 0.0)
        {
            CAPTURE(state);
            CAPTURE(progress);
            const auto is_near = [](double a, double b) { return std::abs(a - b) < 0.001; };
            const std::optional<AnimatorStateInfo> current = this->Control().GetCurrentState();
            REQUIRE(current.has_value());
            CHECK(current->name == AnimatorId(state));
            CAPTURE(current->progress);
            CHECK(is_near(current->progress, progress));
            const std::optional<AnimatorStateInfo> next = this->Control().GetNextState();
            CHECK(this->Control().IsInTransition() == !next_state.empty());
            REQUIRE(next.has_value() == !next_state.empty());
            if (next)
            {
                CHECK(next->name == AnimatorId(next_state));
                CAPTURE(next->progress);
                CHECK(is_near(next->progress, next_progress));
            }
            CAPTURE(this->Output().weight);
            CHECK(is_near(this->Output().weight, weight));
        }

        void CheckFlags(bool finished, bool hold, bool held)
        {
            CHECK(this->Output().has_finished_transition == finished);
            CHECK(this->Output().should_hold_pose == hold);
            CHECK(this->Output().blends_from_held_pose == held);
        }
    };

    // 14 個の関数を 1 回ずつ呼ぶ。使えない相手なので、読む関数はどれも 0、偽、空。
    void CallAllOnUnusable(AnimatorControl control)
    {
        const AnimatorId id("Go");
        control.SetFloat(id, 1.0f);
        control.SetInteger(id, 1);
        control.SetBool(id, true);
        control.SetTrigger(id);
        control.ResetTrigger(id);
        CHECK(control.GetFloat(id) == 0.0f);
        CHECK(control.GetInteger(id) == 0);
        CHECK_FALSE(control.GetBool(id));
        control.Play(id);
        control.CrossFade(id, 0.5f);
        control.CrossFadeInFixedTime(id, 0.5f);
        CHECK_FALSE(control.GetCurrentState().has_value());
        CHECK_FALSE(control.GetNextState().has_value());
        CHECK_FALSE(control.IsInTransition());
    }

    const std::vector<Request>& RunRequests()
    {
        static const std::vector<Request> REQUESTS = {
            [](AnimatorControl control) { control.Play("Run"); },
            [](AnimatorControl control) { control.CrossFade("Run", 0.5f); },
            [](AnimatorControl control) { control.CrossFadeInFixedTime("Run", 0.5f); },
        };
        return REQUESTS;
    }

    void WriteWhileDisabled(AnimatorControl control, const Request& request)
    {
        control.SetBool("Go", true);
        control.SetFloat("Speed", 1.5f);
        control.SetTrigger("Jump");
        request(control);
        CHECK_FALSE(control.GetBool("Go"));
        CHECK(control.GetFloat("Speed") == 0.0f);
    }

    void CheckInitialValues(AnimatorControl control)
    {
        CHECK_FALSE(control.GetBool("Go"));
        CHECK(control.GetFloat("Speed") == 0.5f);
        CHECK_FALSE(control.GetBool("Jump"));
    }

    void WriteAll(AnimatorControl control)
    {
        control.SetBool("Go", true);
        control.SetFloat("Speed", 1.5f);
        control.SetTrigger("Jump");
        control.Play("Run");
    }

    void CheckWrittenValues(AnimatorControl control)
    {
        CHECK(control.GetBool("Go"));
        CHECK(control.GetFloat("Speed") == 1.5f);
        CHECK(control.GetBool("Jump"));
    }
}

TEST_CASE("animator control: cross fade moves the weight first and the next state later")
{
    ControlFixture f;
    f.Update(1);
    f.Control().CrossFadeInFixedTime("Walk", 0.4f);
    CHECK_FALSE(f.Control().IsInTransition()); // 次の更新まで効かない
    f.Update(1);
    f.Check("Idle", 0.2, "Walk", 0.0, 0.25);
    f.CheckFlags(false, false, false);
    f.Update(1);
    f.Check("Idle", 0.3, "Walk", 0.1, 0.5);
    f.Update(2);
    f.Check("Walk", 0.3);
}

TEST_CASE("animator control: play switches without advancing")
{
    ControlFixture f;
    f.Update(3);
    f.Control().Play("Walk");
    f.Update(1);
    f.Check("Walk", 0.0);
    f.CheckFlags(false, false, false);
    f.Update(1);
    f.Check("Walk", 0.1);
    f.CheckFlags(false, false, false);
}

TEST_CASE("animator control: play cancels a transition")
{
    ControlFixture f;
    f.StartGoTransition();
    f.Control().Play("Run");
    f.Update(1);
    f.Check("Run", 0.0);
    f.CheckFlags(false, false, false);
}

TEST_CASE("animator control: play on the same state continues")
{
    ControlFixture f;
    f.Update(3);
    SUBCASE("without a progress")
    {
        f.Control().Play("Idle");
        f.Update(1);
        f.Check("Idle", 0.3);
    }
    SUBCASE("from the start")
    {
        f.Control().Play("Idle", 0.0f);
        f.Update(1);
        f.Check("Idle", 0.0);
    }
    SUBCASE("another state with a progress")
    {
        f.Control().Play("Walk", 0.6f);
        f.Update(1);
        f.Check("Walk", 0.6);
    }
}

TEST_CASE("animator control: cross fade is relative to the source")
{
    Asset::AnimatorControllerDesc desc = MakeControlController();
    desc.states[0].motion = LONG_CLIP_REF;
    ControlFixture f(std::move(desc));
    Asset::BoneTrack track;
    track.bone = "hips";
    track.rotation_keys = {{0.0f, {0.0f, 0.0f, 0.0f, 1.0f}}, {2.0f, {0.0f, 0.0f, 0.0f, 1.0f}}};
    Asset::AnimationClip clip;
    clip.tracks.push_back(std::move(track));
    f.controllers.AddClip(LONG_CLIP_REF, std::move(clip));

    f.Control().CrossFade("Walk", 0.5f);
    f.Update(1);
    f.Check("Idle", 0.05, "Walk", 0.0, 0.1);
    f.Update(1);
    f.Check("Idle", 0.1, "Walk", 0.1, 0.2);
}

TEST_CASE("animator control: cross fade follows the source speed")
{
    for (const float speed : {0.0f, 0.5f, 1.0f, 2.0f})
    {
        for (const bool is_fixed_time : {false, true})
        {
            CAPTURE(speed);
            CAPTURE(is_fixed_time);
            Asset::AnimatorControllerDesc desc = MakeControlController();
            desc.states[0].speed = speed;
            ControlFixture f(std::move(desc));
            if (is_fixed_time)
            {
                f.Control().CrossFadeInFixedTime("Walk", 0.5f);
            }
            else
            {
                f.Control().CrossFade("Walk", 0.5f);
            }
            const double weight = is_fixed_time ? 0.2 : 0.2 * speed;
            f.Update(1);
            f.Check("Idle", 0.1 * speed, "Walk", 0.0, weight);
            f.Update(1);
            f.Check("Idle", 0.2 * speed, "Walk", 0.1, 2.0 * weight);
        }
    }
}

TEST_CASE("animator control: cross fade during a transition holds the pose")
{
    ControlFixture f;
    f.StartGoTransition();
    f.Control().CrossFadeInFixedTime("Run", 0.4f);
    f.Update(1);
    f.Check("Idle", 0.4, "Run", 0.0, 0.25);
    f.CheckFlags(false, true, true);
    f.Update(1);
    f.Check("Idle", 0.4, "Run", 0.1, 0.5);
    f.CheckFlags(false, false, true);
}

TEST_CASE("animator control: cross fade to the same state does nothing")
{
    ControlFixture f;
    SUBCASE("while no transition runs")
    {
        f.Update(1);
        f.Control().CrossFade("Idle", 0.5f);
        f.Update(1);
        f.Check("Idle", 0.2);
        f.CheckFlags(false, false, false);
        f.Control().CrossFade("Idle", 0.0f);
        f.Update(1);
        f.Check("Idle", 0.3);
        f.CheckFlags(false, false, false);
    }
    SUBCASE("the destination of a running transition starts again")
    {
        f.StartGoTransition();
        f.Control().CrossFadeInFixedTime("Walk", 0.4f);
        f.Update(1);
        f.Check("Idle", 0.4, "Walk", 0.0, 0.25);
    }
}

TEST_CASE("animator control: a play progress is used as given")
{
    struct Case
    {
        std::string_view state;
        float progress;
        double expected;
    };
    for (const Case& c :
         {Case{"Walk", -0.25f, -0.25}, Case{"Walk", NOT_A_NUMBER, 0.0}, Case{"Walk", POSITIVE_INFINITY, 0.0},
          Case{"Walk", -POSITIVE_INFINITY, 0.0}, Case{"Idle", NOT_A_NUMBER, 0.0}})
    {
        CAPTURE(c.progress);
        ControlFixture f;
        f.Update(3);
        f.Control().Play(c.state, c.progress);
        f.Update(1);
        f.Check(c.state, c.expected);
        f.CheckFlags(false, false, false);
        f.Update(1);
        f.Check(c.state, c.expected + 0.1);
        f.CheckFlags(false, false, false);
    }
}

TEST_CASE("animator control: a cross fade length that is not finite is zero")
{
    for (const float duration : {NOT_A_NUMBER, POSITIVE_INFINITY, -POSITIVE_INFINITY})
    {
        for (const bool is_fixed_time : {false, true})
        {
            CAPTURE(duration);
            CAPTURE(is_fixed_time);
            ControlFixture f;
            f.Update(1);
            if (is_fixed_time)
            {
                f.Control().CrossFadeInFixedTime("Walk", duration);
            }
            else
            {
                f.Control().CrossFade("Walk", duration);
            }
            f.Update(1);
            f.Check("Walk", 0.0);
            f.CheckFlags(true, false, false);
            f.Update(1);
            f.Check("Walk", 0.1);
            f.CheckFlags(false, false, false);
        }
    }
}

TEST_CASE("animator control: the last request of a frame wins")
{
    ControlFixture f;
    SUBCASE("cross fade")
    {
        f.Control().Play("Walk");
        f.Control().CrossFadeInFixedTime("Run", 0.4f);
        f.Update(1);
        f.Check("Idle", 0.1, "Run", 0.0, 0.25);
    }
    SUBCASE("play")
    {
        f.Control().CrossFadeInFixedTime("Run", 0.4f);
        f.Control().Play("Walk");
        f.Update(1);
        f.Check("Walk", 0.0);
        f.Update(1);
        f.Check("Walk", 0.1);
    }
}

TEST_CASE("animator control: a cross fade without length switches at once")
{
    for (const float duration : {0.0f, -1.0f})
    {
        for (const bool interrupts : {false, true})
        {
            CAPTURE(duration);
            CAPTURE(interrupts);
            ControlFixture f;
            const std::string_view destination = interrupts ? "Run" : "Walk";
            if (interrupts)
            {
                f.StartGoTransition();
            }
            f.Control().CrossFade(destination, duration);
            f.Update(1);
            f.Check(destination, 0.0);
            f.CheckFlags(true, false, false);
            f.Update(1);
            f.Check(destination, 0.1);
            f.CheckFlags(false, false, false);
        }
    }
}

TEST_CASE("animator control: a short cross fade finishes in its first update")
{
    for (const bool interrupts : {false, true})
    {
        CAPTURE(interrupts);
        ControlFixture f;
        const std::string_view destination = interrupts ? "Run" : "Walk";
        if (interrupts)
        {
            f.StartGoTransition();
        }
        f.Control().CrossFadeInFixedTime(destination, 0.05f);
        f.Update(1);
        f.Check(destination, 0.0);
        f.CheckFlags(true, false, false);
        f.Update(1);
        f.Check(destination, 0.1);
        f.CheckFlags(false, false, false);
    }
}

TEST_CASE("animator control: a cross fade is not interrupted")
{
    Asset::AnimatorControllerDesc desc = MakeControlController();
    desc.states[0].transitions.push_back(MakeBoolTransition(2, 3, true, 0.5f));
    for (Asset::AnimatorTransitionDesc& transition : desc.states[0].transitions)
    {
        transition.interruption_source = Asset::TransitionInterruptionSource::CurrentState;
    }
    ControlFixture f(std::move(desc));
    f.Control().CrossFadeInFixedTime("Walk", 0.4f);
    f.Update(1);
    f.Control().SetTrigger("Jump");
    f.Update(1);
    f.Check("Idle", 0.2, "Walk", 0.1, 0.5);
    f.Update(2);
    f.Check("Walk", 0.3);
    CHECK(f.Control().GetBool("Jump"));
}

TEST_CASE("animator control: an unknown state warns and keeps moving")
{
    ControlFixture f;
    f.Update(1);
    f.Control().Play("None");
    f.Control().CrossFade("None", 0.5f);
    f.Update(1);
    f.Check("Idle", 0.2);
    REQUIRE(f.log.warnings.size() == 2);
    for (const std::string& warning : f.log.warnings)
    {
        CHECK(warning.contains("None"));
    }
    // 先に呼んだ頼みは、無い名前では消えない。
    f.Control().Play("Run");
    f.Control().Play("None");
    f.Update(1);
    f.Check("Run", 0.0);
}

TEST_CASE("animator control: an unknown or mismatched parameter warns")
{
    ControlFixture f;
    f.Control().SetFloat("None", 1.0f);
    f.Control().SetBool("Speed", true);
    CHECK(f.Control().GetInteger("Go") == 0);
    CHECK(f.Control().GetFloat("None") == 0.0f);
    CHECK(f.log.warnings.size() == 4);
    CHECK(f.Control().GetFloat("Speed") == 0.5f);
}

TEST_CASE("animator control: set trigger on a bool stays true")
{
    ControlFixture f;
    f.Control().SetTrigger("Go");
    f.Update(2);
    f.Check("Idle", 0.2, "Walk", 0.1, 0.2);
    CHECK(f.Control().GetBool("Go"));
    CHECK(f.log.warnings.empty());
}

TEST_CASE("animator control: trigger and bool functions work on both")
{
    ControlFixture f;
    f.Control().SetBool("Jump", true);
    CHECK(f.Control().GetBool("Jump"));
    f.Control().SetBool("Jump", false);
    CHECK_FALSE(f.Control().GetBool("Jump"));
    f.Control().SetTrigger("Go");
    CHECK(f.Control().GetBool("Go"));
    f.Control().ResetTrigger("Go");
    CHECK_FALSE(f.Control().GetBool("Go"));
    CHECK(f.log.warnings.empty());
}

TEST_CASE("animator control: values are written and read back")
{
    ControlFixture f;
    f.Update(1);
    CHECK(f.Control().GetInteger("Count") == 2);
    f.Control().SetInteger("Count", 5);
    CHECK(f.Control().GetInteger("Count") == 5);
    f.Control().SetFloat("Speed", 1.5f);
    CHECK(f.Control().GetFloat("Speed") == 1.5f);
    f.Control().SetTrigger("Jump");
    CHECK(f.Control().GetBool("Jump"));
    f.Control().ResetTrigger("Jump");
    CHECK_FALSE(f.Control().GetBool("Jump"));
    f.Update(1);
    CHECK(f.Control().GetInteger("Count") == 5);
    CHECK(f.Control().GetFloat("Speed") == 1.5f);
    CHECK_FALSE(f.Control().GetBool("Jump"));
    f.Control().SetFloat("Speed", NOT_A_NUMBER);
    CHECK(std::isnan(f.Control().GetFloat("Speed")));
    CHECK(f.log.warnings.empty());
}

TEST_CASE("animator control: an unusable controller only warns")
{
    ControlFixture f;
    SUBCASE("empty")
    {
        f.SetController({});
    }
    SUBCASE("unreadable")
    {
        f.SetController(MISSING_REF);
    }
    SUBCASE("without states")
    {
        f.controllers.Replace(CONTROLLER_REF, {});
    }
    CallAllOnUnusable(f.Control());
    CHECK(f.log.warnings.size() == 14);
}

TEST_CASE("animator control: a destroyed entity only warns")
{
    ControlFixture f;
    f.scene.DestroyEntity(f.root);
    CallAllOnUnusable(f.Control());
    CHECK(f.log.warnings.size() == 14);
    const Entity plain = *f.scene.CreateEntity(TestGuid(2));
    CallAllOnUnusable(AnimatorControl(f.scene, plain));
    CHECK(f.log.warnings.size() == 28);
}

TEST_CASE("animator control: calling before the first update works")
{
    ControlFixture f;
    f.Control().SetBool("Go", true);
    CHECK(f.Control().GetFloat("Speed") == 0.5f);
    CHECK_FALSE(f.Control().GetCurrentState().has_value());
    f.Update(1);
    f.Check("Idle", 0.1, "Walk", 0.0, 0.0);
    CHECK(f.log.warnings.empty());
}

TEST_CASE("animator control: values set before the first update do not choose the start")
{
    Asset::AnimatorControllerDesc desc = MakeControlController();
    desc.entry_transitions.push_back(
        {.destination = 2, .conditions = {{.parameter = 3, .mode = Asset::AnimatorConditionMode::If}}});
    ControlFixture f(std::move(desc));
    f.Control().SetTrigger("Jump");
    f.Update(1);
    f.Check("Idle", 0.1);
    CHECK(f.Control().GetBool("Jump"));
}

TEST_CASE("animator control: writes on a disabled entity are dropped")
{
    for (const Request& request : RunRequests())
    {
        for (const bool replaces : {false, true})
        {
            CAPTURE(replaces);
            ControlFixture f;
            f.Update(3);
            f.SetActive(false);
            if (replaces)
            {
                f.SetController(OTHER_REF);
            }
            WriteWhileDisabled(f.Control(), request);
            f.Update(1);
            WriteWhileDisabled(f.Control(), request);
            CHECK(f.log.warnings.size() == 2);
            f.Update(1);
            f.SetActive(true);
            f.Update(1);
            f.Check("Idle", 0.1);
            CheckInitialValues(f.Control());
        }
    }
}

TEST_CASE("animator control: writes before the first run of a disabled entity")
{
    for (const Request& request : RunRequests())
    {
        for (const bool replaces : {false, true})
        {
            CAPTURE(replaces);
            ControlFixture f;
            f.SetActive(false);
            WriteWhileDisabled(f.Control(), request);
            CHECK(f.log.warnings.size() == 6);
            f.Update(2);
            if (replaces)
            {
                f.SetController(OTHER_REF);
            }
            WriteWhileDisabled(f.Control(), request);
            CHECK(f.log.warnings.size() == 12);
            f.SetActive(true);
            f.Update(1);
            f.Check("Idle", 0.1);
            CheckInitialValues(f.Control());
        }
    }
}

TEST_CASE("animator control: writes just before disabling are dropped")
{
    ControlFixture f;
    f.Control().SetBool("Go", true);
    f.Control().Play("Run");
    f.SetActive(false);
    f.Control().SetBool("Go", true);
    f.Update(1);
    f.SetActive(true);
    f.Update(1);
    f.Check("Idle", 0.1);
    CHECK_FALSE(f.Control().GetBool("Go"));
    CHECK(f.log.warnings.empty());
}

TEST_CASE("animator control: state queries on a disabled entity are empty")
{
    ControlFixture f;
    f.StartGoTransition();
    f.SetActive(false);
    CHECK_FALSE(f.Control().GetCurrentState().has_value());
    CHECK_FALSE(f.Control().GetNextState().has_value());
    CHECK_FALSE(f.Control().IsInTransition());
    CHECK(f.log.warnings.empty());
}

TEST_CASE("animator control: a disabled entity starts after it is enabled")
{
    for (const bool is_readable : {true, false})
    {
        CAPTURE(is_readable);
        ControlFixture f;
        f.SetController(is_readable ? CONTROLLER_REF : MISSING_REF);
        f.SetActive(false);
        f.Update(2);
        REQUIRE(f.root.Has<AnimatorControllerPlayback>());
        CHECK(f.Output().current.state == -1);
        f.SetActive(true);
        f.Update(1);
        if (!is_readable)
        {
            CHECK(f.Output().current.state == -1);
            f.SetController(CONTROLLER_REF);
            f.Update(1);
        }
        f.Check("Idle", 0.1);
        CHECK(f.Control().GetFloat("Speed") == 0.5f);
    }
}

TEST_CASE("animator control: a request on the enabling frame works")
{
    ControlFixture f;
    f.Update(3);
    f.SetActive(false);
    f.Update(2);
    f.SetActive(true);
    f.Control().Play("Run");
    f.Update(1);
    f.Check("Run", 0.0);
}

TEST_CASE("animator control: a request on a disabled animator waits")
{
    ControlFixture f;
    f.Update(3);
    f.root.Get<Animator>().enabled = false;
    f.Control().Play("Run");
    f.Update(2);
    f.Check("Idle", 0.3);
    f.root.Get<Animator>().enabled = true;
    f.Update(1);
    f.Check("Run", 0.0);
}

TEST_CASE("animator control: values and requests on a disabled animator survive")
{
    enum class Start
    {
        BeforeFirstUpdate,
        AfterUpdates,
        AfterReplacement,
    };
    for (const Start start : {Start::BeforeFirstUpdate, Start::AfterUpdates, Start::AfterReplacement})
    {
        for (const bool cross_fades : {false, true})
        {
            CAPTURE(static_cast<int32_t>(start));
            CAPTURE(cross_fades);
            ControlFixture f;
            if (start != Start::BeforeFirstUpdate)
            {
                f.Update(3);
            }
            if (start == Start::AfterReplacement)
            {
                f.SetController(OTHER_REF);
            }
            f.root.Get<Animator>().enabled = false;
            if (cross_fades)
            {
                f.Control().SetFloat("Speed", 1.5f);
                f.Control().CrossFadeInFixedTime("Run", 0.4f);
            }
            else
            {
                WriteAll(f.Control());
                CheckWrittenValues(f.Control());
            }
            f.Update(2);
            f.root.Get<Animator>().enabled = true;
            f.Update(1);
            if (cross_fades)
            {
                f.Check("Idle", start == Start::AfterUpdates ? 0.4 : 0.1, "Run", 0.0, 0.25);
                CHECK(f.Control().GetFloat("Speed") == 1.5f);
            }
            else
            {
                f.Check("Run", 0.0);
                CheckWrittenValues(f.Control());
            }
            CHECK(f.log.warnings.empty());
        }
    }
}

TEST_CASE("animator control: calls right after a replacement work")
{
    ControlFixture f;
    f.Update(3);
    f.SetController(OTHER_REF);
    WriteAll(f.Control());
    CheckWrittenValues(f.Control());
    f.Update(1);
    f.Check("Run", 0.0);
    CheckWrittenValues(f.Control());
    CHECK(f.log.warnings.empty());
}

TEST_CASE("animator control: a replaced controller drops the old request")
{
    ControlFixture f;
    f.Update(1);
    f.Control().Play("Run");
    Asset::AnimatorControllerDesc desc;
    desc.states = {{.name = "Stand"}, {.name = "Walk"}};
    desc.default_state = 0;
    f.controllers.Replace(CONTROLLER_REF, std::move(desc));
    SUBCASE("no new request")
    {
        f.Update(1);
        f.Check("Stand", 0.1);
    }
    SUBCASE("a new request")
    {
        f.Control().Play("Walk");
        f.Update(1);
        f.Check("Walk", 0.0);
    }
}

TEST_CASE("animator control: a call on an unreadable controller restarts on return")
{
    ControlFixture f;
    f.StartGoTransition();
    f.SetController(MISSING_REF);
    CHECK(f.Control().GetFloat("Speed") == 0.0f);
    CHECK(f.log.warnings.size() == 1);
    f.SetController(CONTROLLER_REF);
    CHECK_FALSE(f.Control().GetBool("Go"));
    f.Update(1);
    f.Check("Idle", 0.1);
}

TEST_CASE("animator control: ids and names are the same")
{
    const auto run = [](auto key) {
        ControlFixture f;
        AnimatorControl control = f.Control();
        f.Update(1);
        control.SetFloat(key("Speed"), 1.5f);
        CHECK(control.GetFloat(key("Speed")) == 1.5f);
        control.SetInteger(key("Count"), 5);
        CHECK(control.GetInteger(key("Count")) == 5);
        control.SetTrigger(key("Jump"));
        CHECK(control.GetBool(key("Jump")));
        control.ResetTrigger(key("Jump"));
        CHECK_FALSE(control.GetBool(key("Jump")));
        control.Play(key("Run"), 0.6f);
        f.Update(1);
        f.Check("Run", 0.6);
        control.CrossFadeInFixedTime(key("Idle"), 0.4f);
        f.Update(1);
        f.Check("Run", 0.7, "Idle", 0.0, 0.25);
        control.CrossFade(key("Walk"), 0.5f);
        f.Update(1);
        f.Check("Run", 0.8, "Walk", 0.0, 0.2);
        f.CheckFlags(false, true, true);
        control.Play(key("Idle"));
        f.Update(1);
        f.Check("Idle", 0.0);
        control.SetBool(key("Go"), true);
        CHECK(control.GetBool(key("Go")));
        f.Update(1);
        f.Check("Idle", 0.1, "Walk", 0.0, 0.0);
        CHECK(f.log.warnings.empty());
    };
    SUBCASE("ids")
    {
        run([](std::string_view name) { return AnimatorId(name); });
    }
    SUBCASE("names")
    {
        run([](std::string_view name) { return name; });
    }
}

TEST_CASE("animator control: one hundred calls per frame do not allocate")
{
    const auto run = [](auto speed, auto go, auto walk) {
        ControlFixture f;
        AnimatorControl control = f.Control();
        const auto step = [&](int32_t frames) {
            for (int32_t frame = 0; frame < frames; ++frame)
            {
                for (int32_t i = 0; i < 20; ++i)
                {
                    control.SetFloat(speed, 1.0f);
                    control.SetBool(go, control.GetFloat(speed) > 2.0f);
                    std::ignore = control.GetCurrentState();
                    control.CrossFade(walk, 0.5f);
                }
                f.Update(1);
            }
        };
        step(60);
        const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
        step(600);
        CHECK(SDEngine::Tests::GetThreadAllocationCount() == before);
        CHECK(f.Control().IsInTransition());
    };
    SUBCASE("ids")
    {
        run(AnimatorId("Speed"), AnimatorId("Go"), AnimatorId("Walk"));
    }
    SUBCASE("names")
    {
        run(std::string_view("Speed"), std::string_view("Go"), std::string_view("Walk"));
    }
}
