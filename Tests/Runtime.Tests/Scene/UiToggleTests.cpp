#include <functional>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "Common/TestGuid.h"
#include "Core/TaskScheduler.h"
#include "EditorLink/UiSceneFixture.h"
#include "RenderPipeline/UI/UiDrawList.h"
#include "Runtime/RenderExtractSystem.h"
#include "Runtime/UiExtractSystem.h"
#include "Scene/PlayController.h"
#include "Scene/PlayInput.h"
#include "Scene/SceneLoader.h"
#include "Scene/SceneWriter.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"
#include "Scene/SystemTestHelpers.h"
#include "Scene/UI/SelectableState.h"
#include "Scene/UI/Toggle.h"
#include "Scene/UI/ToggleGroup.h"
#include "Scene/UI/ToggleState.h"
#include "Scene/UI/UiGraphicTint.h"

// Toggle と Toggle Group の切り替えと、印の見え方。
// 入力は InputCollector に入れ、登録されたシステムをランタイムと同じ SystemRunner で 1 フレームずつ回す。
namespace
{
    using SDEngine::Color;
    using SDEngine::EntityRef;
    using SDEngine::FrameTiming;
    using SDEngine::Guid;
    using SDEngine::InputEvent;
    using SDEngine::InputEventType;
    using SDEngine::MouseButton;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::EntityInfo;
    using SDEngine::Scene::Image;
    using SDEngine::Scene::PlayInput;
    using SDEngine::Scene::PlayState;
    using SDEngine::Scene::RectTransform;
    using SDEngine::Scene::SystemDesc;
    using SDEngine::Scene::Toggle;
    using SDEngine::Scene::ToggleGroup;
    using SDEngine::Scene::ToggleState;
    using SDEngine::Scene::UiGraphicTint;
    using SDEngine::Scene::WasChangedByUser;
    using SDEngine::Tests::TestGuid;

    // Toggle の中心。ウィンドウの座標でも、Canvas の座標でも Y は 150。
    constexpr float A_X = 50.0f;
    constexpr float B_X = 150.0f;
    constexpr float C_X = 250.0f;
    constexpr float CENTER_Y = 150.0f;

    // スクリプトの代わりのシステム。中身は、テストがフレームごとに替える。
    class ScriptSystem final : public SDEngine::Scene::ISystem
    {
      public:
        explicit ScriptSystem(const std::function<void()>* script) : script(script)
        {
        }

        void Update(SDEngine::Scene::SystemContext&) override
        {
            if (*this->script)
            {
                (*this->script)();
            }
        }

      private:
        const std::function<void()>* script;
    };

    struct ToggleOptions
    {
        // 偽なら、SystemRunner に play_input を渡さず、is_playing を真にして回す。
        bool passes_input = true;
        PlayState state = PlayState::Playing;
    };

    // 画面は 400 × 300、倍率 1。Canvas だけを置く。Toggle はテストが足す。
    struct ToggleFixture
    {
        explicit ToggleFixture(ToggleOptions options = {}) : passes_input(options.passes_input)
        {
            std::vector<SystemDesc> table;
            for (const char* name : {"PlayInputSystem", "UiPointerSystem", "UiSelectableSystem", "UiToggleSystem",
                                     "UiToggleVisualSystem", "UiSelectableColorSystem", "UiLayoutSystem"})
            {
                const auto desc = SDEngine::Scene::SystemRegistry::Get().Find(name);
                REQUIRE(desc.has_value());
                table.push_back(desc->get());
            }
            table.push_back(this->MakeScriptDesc("ToggleScript", FrameTiming::Simulation, &this->script, {}));
            // 名前の順で UI のシステムより前に並ぶ、入力を読むシステム。UI のシステムが先に動くことを見る。
            table.push_back(this->MakeScriptDesc("AToggleReader", FrameTiming::Initialization, &this->early_script,
                                                 {.after = {"PlayInputSystem"}}));
            const auto schedule = SDEngine::Scene::BuildSchedule(table);
            REQUIRE(schedule.has_value());
            this->runner.emplace(*schedule);
            this->controller.SetState(options.state);
            this->ui.scene.SetUiScreenSize({400, 300});
            this->canvas = this->ui.MakeCanvas();
            this->play_input.collector.Collect(std::initializer_list<InputEvent>{
                {.type = InputEventType::FocusGained}, {.type = InputEventType::MouseMove, .x = 10.0f, .y = 10.0f}});
        }

        static SystemDesc MakeScriptDesc(const char* name, FrameTiming timing, const std::function<void()>* script,
                                         SDEngine::Scene::SystemOptions options)
        {
            return SDEngine::Tests::MakeDesc(
                name, timing, [script]() { return std::make_unique<ScriptSystem>(script); }, std::move(options));
        }

        Entity MakeGroup(bool allow_switch_off = false)
        {
            Entity entity = this->ui.Make();
            entity.Add(ToggleGroup{.allow_switch_off = allow_switch_off});
            return entity;
        }

        // 40 × 40 の背景と、その子の印（中央、20 × 20）を作る。
        Entity MakeToggle(Entity parent, float center_x, bool is_on, std::optional<Entity> group = std::nullopt)
        {
            Entity entity = this->ui.MakeImage(parent, {.anchor_min = {0.0f, 0.0f},
                                                        .anchor_max = {0.0f, 0.0f},
                                                        .anchored_position = {center_x, CENTER_Y},
                                                        .size_delta = {40.0f, 40.0f}});
            const Entity mark = this->ui.MakeImage(entity, {.size_delta = {20.0f, 20.0f}});
            Toggle toggle;
            toggle.target_graphic = {entity.GetGuid()};
            toggle.is_on = is_on;
            toggle.graphic = {mark.GetGuid()};
            toggle.group = group ? EntityRef{group->GetGuid()} : EntityRef{};
            entity.Add(toggle);
            return entity;
        }

        Entity MakeToggle(float center_x, bool is_on, std::optional<Entity> group = std::nullopt)
        {
            return this->MakeToggle(*this->canvas, center_x, is_on, group);
        }

        void RunFrame()
        {
            this->scheduler.BeginFrame();
            if (!this->passes_input)
            {
                this->runner->Run(this->ui.scene, SDEngine::Scene::FrameAdvance{.run_play_only = true}, FRAME_SECONDS);
                return;
            }
            this->play_input.play_state = this->controller.GetState();
            this->runner->Run(this->ui.scene, this->controller.BeginFrame(), FRAME_SECONDS, &this->play_input);
        }

        void RunFrames(uint32_t count)
        {
            for (uint32_t frame = 0; frame < count; ++frame)
            {
                this->RunFrame();
            }
        }

        // 1 フレームだけ、スクリプトを動かす。
        void RunFrameWithScript(std::function<void()> body)
        {
            this->script = std::move(body);
            this->RunFrame();
            this->script = nullptr;
        }

        void Press(float x, float y = CENTER_Y)
        {
            this->play_input.collector.Collect(
                std::initializer_list<InputEvent>{{.type = InputEventType::MouseMove, .x = x, .y = y},
                                                  {.type = InputEventType::MouseDown, .button = MouseButton::Left}});
            this->RunFrame();
        }

        void Release()
        {
            this->play_input.collector.Collect(
                std::initializer_list<InputEvent>{{.type = InputEventType::MouseUp, .button = MouseButton::Left}});
            this->RunFrame();
        }

        // 中で押して、中で離す。
        void Click(float x)
        {
            this->Press(x);
            this->Release();
        }

        [[nodiscard]] Entity GetMark(Entity toggle)
        {
            const std::optional<Entity> mark = this->ui.scene.FindEntity(toggle.Read<Toggle>().graphic.guid);
            REQUIRE(mark.has_value());
            return *mark;
        }

        [[nodiscard]] bool IsMarkVisible(Entity toggle)
        {
            const Entity mark = this->GetMark(toggle);
            REQUIRE(mark.Has<UiGraphicTint>());
            return !mark.Read<UiGraphicTint>().is_hidden;
        }

        static constexpr float FRAME_SECONDS = 0.125f;

        bool passes_input;
        std::function<void()> script;
        std::function<void()> early_script;
        SDEngine::TaskScheduler scheduler;
        std::optional<SDEngine::Scene::SystemRunner> runner;
        SDEngine::Tests::UiSceneFixture ui;
        SDEngine::Scene::PlayController controller;
        PlayInput play_input;
        std::optional<Entity> canvas;
    };

    bool IsOn(Entity toggle)
    {
        return toggle.Read<Toggle>().is_on;
    }

    void SetOn(Entity toggle, bool is_on)
    {
        toggle.Get<Toggle>().is_on = is_on;
    }
}

TEST_CASE("ui toggle: click flips is on")
{
    ToggleFixture fixture;
    const Entity a = fixture.MakeToggle(A_X, false);
    fixture.RunFrame();

    fixture.Press(A_X);
    CHECK_FALSE(IsOn(a));
    CHECK_FALSE(WasChangedByUser(a));
    fixture.Release();
    CHECK(IsOn(a));
    CHECK(WasChangedByUser(a));
    fixture.RunFrame();
    CHECK(IsOn(a));
    CHECK_FALSE(WasChangedByUser(a));
    fixture.Press(A_X);
    CHECK(IsOn(a));
    CHECK_FALSE(WasChangedByUser(a));
    fixture.Release();
    CHECK_FALSE(IsOn(a));
    CHECK(WasChangedByUser(a));
}

TEST_CASE("ui toggle: early script reads the click in the same frame")
{
    ToggleFixture fixture;
    const Entity a = fixture.MakeToggle(A_X, false);
    fixture.RunFrame();
    bool read_on = false;
    bool read_changed = false;
    fixture.early_script = [&]() {
        read_on = IsOn(a);
        read_changed = WasChangedByUser(a);
    };
    fixture.Press(A_X);
    CHECK_FALSE(read_on);
    CHECK_FALSE(read_changed);
    fixture.Release();
    CHECK(read_on);
    CHECK(read_changed);
}

TEST_CASE("ui toggle: script write changes the mark only")
{
    ToggleFixture fixture;
    const Entity a = fixture.MakeToggle(A_X, false);
    fixture.RunFrame();
    CHECK_FALSE(fixture.IsMarkVisible(a));
    fixture.RunFrameWithScript([&]() { SetOn(a, true); });
    CHECK(IsOn(a));
    CHECK(fixture.IsMarkVisible(a));
    CHECK_FALSE(WasChangedByUser(a));
    fixture.RunFrame();
    CHECK_FALSE(WasChangedByUser(a));
}

TEST_CASE("ui toggle: hidden mark is not drawn")
{
    ToggleFixture fixture;
    const Entity a = fixture.MakeToggle(A_X, false);
    REQUIRE_FALSE(fixture.GetMark(a).Has<UiGraphicTint>());
    SDEngine::UiExtractSystem extract;
    SDEngine::Scene::SystemContext context{fixture.ui.scene, {}};
    for (const bool is_on : {false, true})
    {
        CAPTURE(is_on);
        SetOn(a, is_on);
        for (uint32_t frame = 0; frame < 3; ++frame)
        {
            CAPTURE(frame);
            fixture.RunFrame();
            extract.Update(context);
            // 背景はいつも並ぶ。
            CHECK(SDEngine::GetRenderExtractContext().ui.images.size() == (is_on ? 2 : 1));
        }
    }
}

TEST_CASE("ui toggle: disabled toggle keeps the mark in sync")
{
    ToggleFixture fixture;
    const Entity a = fixture.MakeToggle(A_X, false);
    a.Get<Toggle>().enabled = false;
    for (const bool is_on : {false, true})
    {
        CAPTURE(is_on);
        SetOn(a, is_on);
        for (uint32_t frame = 0; frame < 2; ++frame)
        {
            CAPTURE(frame);
            fixture.RunFrame();
            CHECK(fixture.IsMarkVisible(a) == is_on);
        }
    }
}

TEST_CASE("ui toggle: hidden mark is not a hit")
{
    ToggleFixture fixture;
    // 印の奥に置く UI。
    const Entity back = fixture.ui.MakeImage(*fixture.canvas, {.anchor_min = {0.0f, 0.0f},
                                                               .anchor_max = {0.0f, 0.0f},
                                                               .anchored_position = {A_X, 250.0f},
                                                               .size_delta = {40.0f, 40.0f}});
    const Entity a = fixture.MakeToggle(A_X, false);
    const Entity mark = fixture.GetMark(a);
    mark.Get<RectTransform>().anchored_position = {0.0f, 100.0f};
    fixture.RunFrame();
    // Canvas の Y 250 は、ウィンドウの Y 50。
    fixture.Press(A_X, 50.0f);
    CHECK(fixture.play_input.ui_pointer.hit == back.GetGuid());
    fixture.Release();
    CHECK_FALSE(IsOn(a));

    SetOn(a, true);
    fixture.RunFrame();
    fixture.Press(A_X, 50.0f);
    CHECK(fixture.play_input.ui_pointer.hit == mark.GetGuid());
}

TEST_CASE("ui toggle: group keeps one on")
{
    ToggleFixture fixture;
    const Entity group = fixture.MakeGroup();
    const Entity other_group = fixture.MakeGroup();
    const Entity a = fixture.MakeToggle(A_X, true, group);
    const Entity b = fixture.MakeToggle(B_X, false, group);
    const Entity c = fixture.MakeToggle(C_X, true, other_group);
    fixture.RunFrame();
    fixture.Click(B_X);
    CHECK_FALSE(IsOn(a));
    CHECK(IsOn(b));
    CHECK(IsOn(c));
}

TEST_CASE("ui toggle: script write in a group")
{
    ToggleFixture fixture;
    const Entity group = fixture.MakeGroup();
    const Entity a = fixture.MakeToggle(A_X, true, group);
    const Entity b = fixture.MakeToggle(B_X, false, group);
    fixture.RunFrame();
    fixture.RunFrameWithScript([&]() { SetOn(b, true); });
    CHECK_FALSE(IsOn(a));
    CHECK(IsOn(b));
    CHECK_FALSE(fixture.IsMarkVisible(a));
    CHECK(fixture.IsMarkVisible(b));
    CHECK_FALSE(WasChangedByUser(a));
    CHECK_FALSE(WasChangedByUser(b));
}

TEST_CASE("ui toggle: switching off is refused")
{
    ToggleFixture fixture;
    const Entity a = fixture.MakeToggle(A_X, true, fixture.MakeGroup(false));
    fixture.RunFrame();
    fixture.Press(A_X);
    fixture.Release();
    CHECK(SDEngine::Scene::WasClicked(a));
    CHECK(IsOn(a));
    CHECK_FALSE(WasChangedByUser(a));
}

TEST_CASE("ui toggle: switching off is allowed")
{
    ToggleFixture fixture;
    const Entity a = fixture.MakeToggle(A_X, true, fixture.MakeGroup(true));
    fixture.RunFrame();
    fixture.Click(A_X);
    CHECK_FALSE(IsOn(a));
    CHECK(WasChangedByUser(a));
}

TEST_CASE("ui toggle: other toggle turned off is reported")
{
    ToggleFixture fixture;
    const Entity group = fixture.MakeGroup();
    const Entity a = fixture.MakeToggle(A_X, true, group);
    const Entity b = fixture.MakeToggle(B_X, false, group);
    const Entity c = fixture.MakeToggle(C_X, false, group);
    fixture.RunFrame();
    fixture.Click(B_X);
    CHECK(WasChangedByUser(a));
    CHECK(WasChangedByUser(b));
    // もとからオフのものは、変わっていない。
    CHECK_FALSE(WasChangedByUser(c));
}

TEST_CASE("ui toggle: group without any on")
{
    ToggleFixture fixture;
    const Entity group = fixture.MakeGroup();
    const Entity a = fixture.MakeToggle(A_X, false, group);
    const Entity b = fixture.MakeToggle(B_X, false, group);
    const Entity c = fixture.MakeToggle(C_X, false, group);
    fixture.RunFrames(2);
    CHECK(IsOn(a));
    CHECK_FALSE(IsOn(b));
    CHECK_FALSE(IsOn(c));
    CHECK_FALSE(WasChangedByUser(a));
}

TEST_CASE("ui toggle: last on is restored")
{
    ToggleFixture fixture;
    const Entity group = fixture.MakeGroup();
    const Entity a = fixture.MakeToggle(A_X, false, group);
    const Entity b = fixture.MakeToggle(B_X, true, group);
    const Entity c = fixture.MakeToggle(C_X, false, group);
    fixture.RunFrame();
    fixture.RunFrameWithScript([&]() { SetOn(b, false); });
    CHECK_FALSE(IsOn(a));
    CHECK(IsOn(b));
    CHECK_FALSE(IsOn(c));
    for (const Entity& toggle : {a, b, c})
    {
        CHECK_FALSE(WasChangedByUser(toggle));
    }
}

TEST_CASE("ui toggle: all off is kept when allowed")
{
    ToggleFixture fixture;
    const Entity group = fixture.MakeGroup(true);
    const Entity a = fixture.MakeToggle(A_X, false, group);
    const Entity b = fixture.MakeToggle(B_X, true, group);
    const Entity c = fixture.MakeToggle(C_X, false, group);
    fixture.RunFrame();
    fixture.RunFrameWithScript([&]() { SetOn(b, false); });
    CHECK_FALSE(IsOn(a));
    CHECK_FALSE(IsOn(b));
    CHECK_FALSE(IsOn(c));
}

TEST_CASE("ui toggle: several newly on keep the first")
{
    // 初めにオンの番号と、スクリプトがオンにする 2 つ。残るのは、2 つのうち Hierarchy で前のもの。
    struct Case
    {
        uint32_t initial;
        uint32_t first;
        uint32_t second;
    };
    for (const Case& test : {Case{2, 0, 1}, Case{0, 1, 2}})
    {
        CAPTURE(test.initial);
        ToggleFixture fixture;
        const Entity group = fixture.MakeGroup();
        const std::vector<Entity> toggles{fixture.MakeToggle(A_X, test.initial == 0, group),
                                          fixture.MakeToggle(B_X, test.initial == 1, group),
                                          fixture.MakeToggle(C_X, test.initial == 2, group)};
        fixture.RunFrame();
        fixture.RunFrameWithScript([&]() {
            SetOn(toggles[test.first], true);
            SetOn(toggles[test.second], true);
        });
        for (uint32_t index = 0; index < 3; ++index)
        {
            CAPTURE(index);
            CHECK(IsOn(toggles[index]) == (index == test.first));
            CHECK_FALSE(WasChangedByUser(toggles[index]));
        }
    }
}

TEST_CASE("ui toggle: hierarchy order across canvases")
{
    for (const bool starts_on : {false, true})
    {
        CAPTURE(starts_on);
        ToggleFixture fixture;
        const Entity group = fixture.MakeGroup();
        const Entity b = fixture.MakeToggle(B_X, starts_on, group);
        const Entity front_canvas = fixture.ui.MakeCanvas({.sorting_order = 1});
        fixture.ui.scene.MoveToRoot(front_canvas, 0);
        const Entity a = fixture.MakeToggle(front_canvas, A_X, starts_on, group);
        fixture.RunFrames(2);
        CHECK(IsOn(a));
        CHECK_FALSE(IsOn(b));
    }
}

TEST_CASE("ui toggle: edit while stopped is the new start")
{
    ToggleFixture fixture({.state = PlayState::Stopped});
    const Entity group = fixture.MakeGroup();
    const Entity a = fixture.MakeToggle(A_X, false, group);
    const Entity c = fixture.MakeToggle(C_X, true, group);
    fixture.RunFrame();
    SetOn(c, false);
    fixture.RunFrame();
    CHECK_FALSE(IsOn(a));
    CHECK_FALSE(IsOn(c));
    fixture.controller.SetState(PlayState::Playing);
    fixture.RunFrame();
    CHECK(IsOn(a));
    CHECK_FALSE(IsOn(c));
}

TEST_CASE("ui toggle: state follows the component")
{
    // 一時停止中は was_on を写さないので、付けたときの初めの値が見える。
    ToggleFixture fixture({.state = PlayState::Paused});
    const Entity a = fixture.MakeToggle(A_X, true);
    fixture.RunFrame();
    REQUIRE(a.Has<ToggleState>());
    CHECK(a.Read<ToggleState>().was_on);
    a.Remove<Toggle>();
    fixture.RunFrame();
    CHECK_FALSE(a.Has<ToggleState>());
}

TEST_CASE("ui toggle: disabled group does nothing")
{
    ToggleFixture fixture;
    const Entity group = fixture.MakeGroup();
    group.Get<ToggleGroup>().enabled = false;
    const Entity a = fixture.MakeToggle(A_X, true, group);
    const Entity b = fixture.MakeToggle(B_X, false, group);
    fixture.RunFrame();
    fixture.Click(B_X);
    CHECK(IsOn(a));
    CHECK(IsOn(b));
}

TEST_CASE("ui toggle: hidden member is ignored")
{
    ToggleFixture fixture;
    // オンが 0 でも B を勝手にオンにしないように、オフを許す。
    const Entity group = fixture.MakeGroup(true);
    const Entity a = fixture.MakeToggle(A_X, true, group);
    const Entity b = fixture.MakeToggle(B_X, false, group);
    a.Get<EntityInfo>().is_active = false;
    fixture.RunFrame();
    fixture.Click(B_X);
    CHECK(IsOn(a));
    CHECK(IsOn(b));
    CHECK(WasChangedByUser(b));
}

TEST_CASE("ui toggle: stopped scene is not edited")
{
    ToggleFixture fixture({.state = PlayState::Stopped});
    const Entity group = fixture.MakeGroup();
    const Entity a = fixture.MakeToggle(A_X, true, group);
    const Entity b = fixture.MakeToggle(B_X, true, group);
    fixture.RunFrames(2);
    CHECK(IsOn(a));
    CHECK(IsOn(b));
    CHECK(fixture.IsMarkVisible(a));
    CHECK(fixture.IsMarkVisible(b));
}

TEST_CASE("ui toggle: no play input is treated as stopped")
{
    ToggleFixture fixture({.passes_input = false});
    const Entity group = fixture.MakeGroup();
    const Entity a = fixture.MakeToggle(A_X, true, group);
    const Entity b = fixture.MakeToggle(B_X, true, group);
    fixture.RunFrames(2);
    CHECK(IsOn(a));
    CHECK(IsOn(b));
    CHECK(fixture.IsMarkVisible(a));
    CHECK(fixture.IsMarkVisible(b));
}

TEST_CASE("ui toggle: pause keeps the edit until a step")
{
    ToggleFixture fixture;
    const Entity group = fixture.MakeGroup();
    const Entity a = fixture.MakeToggle(A_X, true, group);
    const Entity c = fixture.MakeToggle(C_X, false, group);
    const auto check_not_reported = [&]() {
        CHECK_FALSE(WasChangedByUser(a));
        CHECK_FALSE(WasChangedByUser(c));
    };
    for (uint32_t frame = 0; frame < 2; ++frame)
    {
        fixture.RunFrame();
        check_not_reported();
    }

    fixture.controller.SetState(PlayState::Paused);
    SetOn(c, true);
    for (uint32_t frame = 0; frame < 2; ++frame)
    {
        CAPTURE(frame);
        fixture.RunFrame();
        CHECK(IsOn(a));
        CHECK(IsOn(c));
        CHECK(fixture.IsMarkVisible(a));
        CHECK(fixture.IsMarkVisible(c));
        REQUIRE(c.Has<ToggleState>());
        CHECK_FALSE(c.Read<ToggleState>().was_on);
        check_not_reported();
    }

    fixture.controller.RequestStep();
    fixture.RunFrame();
    REQUIRE(fixture.controller.GetState() == PlayState::Paused);
    CHECK_FALSE(IsOn(a));
    CHECK(IsOn(c));
    CHECK_FALSE(fixture.IsMarkVisible(a));
    CHECK(fixture.IsMarkVisible(c));
    check_not_reported();
}

TEST_CASE("ui toggle: broken references")
{
    for (const Guid& guid : {Guid{}, TestGuid(9999)})
    {
        CAPTURE(guid == Guid{});
        ToggleFixture fixture;
        const Entity a = fixture.MakeToggle(A_X, false);
        a.Get<Toggle>().graphic = {guid};
        a.Get<Toggle>().group = {guid};
        fixture.RunFrame();
        fixture.Click(A_X);
        CHECK(IsOn(a));
        CHECK(WasChangedByUser(a));
    }
}

TEST_CASE("ui toggle: steady frame does not allocate")
{
    ToggleFixture fixture;
    const Entity group = fixture.MakeGroup();
    const Entity a = fixture.MakeToggle(A_X, true, group);
    fixture.MakeToggle(B_X, false, group);
    fixture.MakeToggle(C_X, false, group);
    fixture.RunFrames(3);
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    fixture.RunFrame();
    CHECK(SDEngine::Tests::GetThreadAllocationCount() == before);
    CHECK(fixture.IsMarkVisible(a));
    CHECK(a.Has<ToggleState>());
}

TEST_CASE("ui toggle: fields round trip")
{
    SDEngine::Scene::Scene scene;
    const Guid guid = TestGuid(1);
    Entity entity = *scene.CreateEntity(guid);
    entity.Add(EntityInfo{.name = "toggle"});
    entity.Add(SDEngine::Scene::Transform{});
    entity.Add(RectTransform{});
    Toggle toggle;
    toggle.enabled = false;
    toggle.interactable = false;
    toggle.target_graphic = {guid};
    toggle.normal_color = {0.125f, 0.25f, 0.375f, 0.5f};
    toggle.highlighted_color = {0.25f, 0.375f, 0.5f, 0.625f};
    toggle.pressed_color = {0.375f, 0.5f, 0.625f, 0.75f};
    toggle.disabled_color = {0.5f, 0.625f, 0.75f, 0.875f};
    toggle.fade_duration = 0.25f;
    toggle.is_on = true;
    toggle.graphic = {guid};
    toggle.group = {guid};
    entity.Add(toggle);
    entity.Add(ToggleGroup{.enabled = false, .allow_switch_off = true});

    const auto text = SDEngine::Scene::WriteSceneYaml(scene);
    REQUIRE(text.has_value());
    CAPTURE(*text);
    for (const char* name : {"--- !u!114 ", "m_TypeName: \"Toggle\"", "m_TypeName: \"ToggleGroup\"",
                             "m_IsOn:", "m_Graphic:", "m_Group:", "m_AllowSwitchOff:"})
    {
        CAPTURE(name);
        CHECK(text->find(name) != std::string::npos);
    }

    SDEngine::Scene::Scene loaded;
    const auto result = SDEngine::Scene::LoadSceneYaml(loaded, *text);
    INFO((result.has_value() ? std::string() : result.error().message));
    REQUIRE(result.has_value());
    const auto loaded_entity = loaded.FindEntity(guid);
    REQUIRE(loaded_entity.has_value());
    REQUIRE(loaded_entity->Has<Toggle>());
    const Toggle& read = loaded_entity->Read<Toggle>();
    CHECK(read.enabled == toggle.enabled);
    CHECK(read.interactable == toggle.interactable);
    CHECK(read.target_graphic == toggle.target_graphic);
    CHECK(read.normal_color == toggle.normal_color);
    CHECK(read.highlighted_color == toggle.highlighted_color);
    CHECK(read.pressed_color == toggle.pressed_color);
    CHECK(read.disabled_color == toggle.disabled_color);
    CHECK(read.fade_duration == toggle.fade_duration);
    CHECK(read.is_on == toggle.is_on);
    CHECK(read.graphic == toggle.graphic);
    CHECK(read.group == toggle.group);
    REQUIRE(loaded_entity->Has<ToggleGroup>());
    CHECK_FALSE(loaded_entity->Read<ToggleGroup>().enabled);
    CHECK(loaded_entity->Read<ToggleGroup>().allow_switch_off);

    const Toggle defaults;
    CHECK_FALSE(defaults.is_on);
    CHECK(defaults.graphic == EntityRef{});
    CHECK(defaults.group == EntityRef{});
    CHECK(ToggleGroup{}.enabled);
    CHECK_FALSE(ToggleGroup{}.allow_switch_off);
}
