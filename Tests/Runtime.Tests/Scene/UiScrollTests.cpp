#include <cmath>
#include <functional>
#include <initializer_list>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "Common/TestGuid.h"
#include "Core/Log.h"
#include "Core/TaskScheduler.h"
#include "EditorLink/UiSceneFixture.h"
#include "Scene/PlayController.h"
#include "Scene/PlayInput.h"
#include "Scene/SceneDigest.h"
#include "Scene/SceneLoader.h"
#include "Scene/SceneWriter.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"
#include "Scene/SystemTestHelpers.h"
#include "Scene/UI/Button.h"
#include "Scene/UI/ContentSizeFitter.h"
#include "Scene/UI/LayoutGroup.h"
#include "Scene/UI/ScrollRect.h"
#include "Scene/UI/ScrollRectState.h"
#include "Scene/UI/SelectableState.h"
#include "Scene/UI/Slider.h"

// Scroll Rect のドラッグ、ホイール、位置の決まり。
// 入力は InputCollector に入れ、登録されたシステムをランタイムと同じ SystemRunner で 1 フレームずつ回す。
namespace
{
    using SDEngine::FrameTiming;
    using SDEngine::Guid;
    using SDEngine::InputEvent;
    using SDEngine::InputEventType;
    using SDEngine::MouseButton;
    using SDEngine::Vector2;
    using SDEngine::Scene::Button;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::EntityInfo;
    using SDEngine::Scene::GetScrollPosition;
    using SDEngine::Scene::PlayState;
    using SDEngine::Scene::RectTransform;
    using SDEngine::Scene::ScrollMovementType;
    using SDEngine::Scene::ScrollRect;
    using SDEngine::Scene::ScrollRectState;
    using SDEngine::Scene::SetScrollPosition;
    using SDEngine::Scene::Slider;
    using SDEngine::Scene::SystemDesc;
    using SDEngine::Scene::Transform;
    using SDEngine::Scene::UiLayoutResult;
    using SDEngine::Scene::WasClicked;
    using SDEngine::Tests::TestGuid;

    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
    constexpr float INFINITE_VALUE = std::numeric_limits<float>::infinity();
    constexpr Vector2 TOP_LEFT{0.0f, 1.0f};
    constexpr ScrollMovementType ALL_MOVEMENTS[] = {ScrollMovementType::Unrestricted, ScrollMovementType::Elastic,
                                                    ScrollMovementType::Clamped};

    bool IsNear(float value, float expected, float tolerance = 0.01f)
    {
        return std::abs(value - expected) <= tolerance;
    }

    void CheckVector(Vector2 value, Vector2 expected)
    {
        CAPTURE(value.x);
        CAPTURE(value.y);
        CHECK(IsNear(value.x, expected.x));
        CHECK(IsNear(value.y, expected.y));
    }

    // アンカーと Pivot が左上。
    RectTransform TopLeftRect(Vector2 size, Vector2 position = {})
    {
        return {.anchor_min = TOP_LEFT,
                .anchor_max = TOP_LEFT,
                .anchored_position = position,
                .size_delta = size,
                .pivot = TOP_LEFT};
    }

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

    struct WarningCapture
    {
        WarningCapture()
            : handle(SDEngine::AddLogSink([this](const SDEngine::LogEntry& entry) {
                  if (entry.level == SDEngine::LogLevel::Warning && entry.category == "UI")
                  {
                      ++this->count;
                  }
              }))
        {
        }

        ~WarningCapture()
        {
            SDEngine::RemoveLogSink(this->handle);
        }

        WarningCapture(const WarningCapture&) = delete;
        WarningCapture& operator=(const WarningCapture&) = delete;

        uint32_t count = 0;
        SDEngine::LogSinkHandle handle;
    };

    struct ScrollOptions
    {
        Vector2 view_size{200.0f, 200.0f};
        Vector2 content_size{200.0f, 600.0f};
        Vector2 content_position;
        ScrollMovementType movement = ScrollMovementType::Clamped;
        bool inertia = false;
        bool horizontal = true;
        bool vertical = true;
        // 真なら、UI の 1 単位が 2 px。枠は画面の全体になる。
        bool has_scale_two = false;
        bool passes_input = true;
        float delta_seconds = 0.1f;
    };

    // 画面は 400 × 400。枠は中心で、倍率 1 なら画面の (100, 100) から (300, 300)。
    struct ScrollFixture
    {
        explicit ScrollFixture(const ScrollOptions& options = {})
            : delta_seconds(options.delta_seconds), passes_input(options.passes_input)
        {
            std::vector<SystemDesc> table;
            for (const char* name : {"PlayInputSystem", "UiPointerSystem", "UiScrollSystem", "UiSelectableSystem",
                                     "UiSliderSystem", "UiSliderVisualSystem", "UiLayoutSystem"})
            {
                const auto desc = SDEngine::Scene::SystemRegistry::Get().Find(name);
                REQUIRE(desc.has_value());
                table.push_back(desc->get());
            }
            table.push_back(
                SDEngine::Tests::MakeDesc("ScrollScript", FrameTiming::Simulation,
                                          [this]() { return std::make_unique<ScriptSystem>(&this->script); }, {}));
            const auto schedule = SDEngine::Scene::BuildSchedule(table);
            REQUIRE(schedule.has_value());
            this->runner.emplace(*schedule);
            this->controller.SetState(PlayState::Playing);
            this->ui.scene.SetUiScreenSize({400, 400});
            this->canvas = options.has_scale_two ? this->MakeScaledCanvas() : this->ui.MakeCanvas();
            this->scroll = this->ui.MakeImage(*this->canvas, {.size_delta = options.view_size});
            this->content =
                this->ui.MakeImage(*this->scroll, TopLeftRect(options.content_size, options.content_position));
            this->scroll->Add(ScrollRect{.content = {this->content->GetGuid()},
                                         .horizontal = options.horizontal,
                                         .vertical = options.vertical,
                                         .movement_type = options.movement,
                                         .inertia = options.inertia});
            this->Inject({{.type = InputEventType::FocusGained}});
            this->MoveTo(10.0f, 10.0f);
        }

        Entity MakeScaledCanvas()
        {
            Entity entity = this->ui.MakeCanvas();
            entity.Add(
                SDEngine::Scene::CanvasScaler{.ui_scale_mode = SDEngine::Scene::CanvasScaleMode::ScaleWithScreenSize,
                                              .reference_resolution = {200.0f, 200.0f}});
            return entity;
        }

        void Inject(std::initializer_list<InputEvent> events)
        {
            this->play_input.collector.Collect(events);
        }

        void RunFrame()
        {
            this->scheduler.BeginFrame();
            if (!this->passes_input)
            {
                this->runner->Run(this->ui.scene, SDEngine::Scene::FrameAdvance{.run_play_only = true},
                                  this->delta_seconds);
                return;
            }
            this->play_input.play_state = this->controller.GetState();
            this->runner->Run(this->ui.scene, this->controller.BeginFrame(), this->delta_seconds, &this->play_input);
        }

        void RunFrames(uint32_t count)
        {
            for (uint32_t frame = 0; frame < count; ++frame)
            {
                this->RunFrame();
            }
        }

        void MoveTo(float x, float y)
        {
            this->cursor = {x, y};
            this->Inject({{.type = InputEventType::MouseMove, .x = x, .y = y}});
            this->RunFrame();
        }

        // 画面の px。y は上が正。
        void MoveBy(float x, float y)
        {
            this->MoveTo(this->cursor.x + x, this->cursor.y - y);
        }

        void Press(float x = 200.0f, float y = 200.0f)
        {
            this->Inject({{.type = InputEventType::MouseMove, .x = x, .y = y},
                          {.type = InputEventType::MouseDown, .button = MouseButton::Left}});
            this->cursor = {x, y};
            this->RunFrame();
        }

        void Release()
        {
            this->Inject({{.type = InputEventType::MouseUp, .button = MouseButton::Left}});
            this->RunFrame();
        }

        void Wheel(float steps)
        {
            this->Inject({{.type = InputEventType::MouseWheel, .wheel = steps}});
            this->RunFrame();
        }

        // 押して、10 px の移動でドラッグを始める。
        void BeginDrag(float x, float y)
        {
            this->Press();
            if (y != 0.0f)
            {
                this->MoveBy(0.0f, std::copysign(10.0f, y));
            }
            else
            {
                this->MoveBy(std::copysign(10.0f, x), 0.0f);
            }
            REQUIRE(this->State().is_dragging);
        }

        // 離さない。
        void Drag(float x, float y)
        {
            this->BeginDrag(x, y);
            this->MoveBy(x, y);
        }

        // 1 フレームだけ、スクリプトで位置を書く。
        void RunFrameWithPosition(Vector2 position)
        {
            this->script = [this, position]() { CHECK(SetScrollPosition(*this->scroll, position)); };
            this->RunFrame();
            this->script = nullptr;
        }

        [[nodiscard]] ScrollRect& Settings()
        {
            return this->scroll->Get<ScrollRect>();
        }

        [[nodiscard]] const ScrollRectState& State() const
        {
            return this->scroll->Read<ScrollRectState>();
        }

        [[nodiscard]] Vector2 GetContentPoint() const
        {
            const UiLayoutResult& layout = this->content->Read<UiLayoutResult>();
            return {layout.world._41, layout.world._42};
        }

        float delta_seconds;
        bool passes_input;
        Vector2 cursor;
        std::function<void()> script;
        SDEngine::TaskScheduler scheduler;
        std::optional<SDEngine::Scene::SystemRunner> runner;
        SDEngine::Tests::UiSceneFixture ui;
        SDEngine::Scene::PlayController controller;
        SDEngine::Scene::PlayInput play_input;
        std::optional<Entity> canvas;
        std::optional<Entity> scroll;
        std::optional<Entity> content;
    };

    void CheckReleased(const ScrollRectState& state)
    {
        CHECK_FALSE(state.is_pressed);
        CHECK_FALSE(state.is_dragging);
    }

    // 速さ 200 で流れ始めるところまで。離したフレームで 1 回減速している。
    void Flick(ScrollFixture& fixture)
    {
        fixture.Drag(0.0f, 20.0f);
        CHECK(IsNear(fixture.State().velocity.y, 200.0f));
        fixture.Release();
    }

    // 中身の子の、中央の Button。
    Entity MakeButton(ScrollFixture& fixture)
    {
        const Entity entity = fixture.ui.MakeImage(*fixture.content, TopLeftRect({100.0f, 60.0f}, {50.0f, -70.0f}));
        Button button;
        button.target_graphic = {entity.GetGuid()};
        entity.Add(button);
        fixture.RunFrame();
        return entity;
    }

    // center は、parent の左上から見た位置（y は上が正）。左端が Value 0。
    Entity MakeSlider(ScrollFixture& fixture, Entity parent, Vector2 center, Vector2 size)
    {
        const Entity entity = fixture.ui.MakeImage(
            parent, {.anchor_min = TOP_LEFT, .anchor_max = TOP_LEFT, .anchored_position = center, .size_delta = size});
        Slider slider;
        slider.target_graphic = {entity.GetGuid()};
        slider.handle_rect = {fixture.ui.MakeImage(entity, {.size_delta = {20.0f, 0.0f}}).GetGuid()};
        entity.Add(slider);
        return entity;
    }
}

TEST_CASE("ui scroll: drag moves the content by the same amount")
{
    ScrollFixture fixture({.content_size = {600.0f, 600.0f}});
    fixture.Drag(-100.0f, 100.0f);
    fixture.Release();
    CheckVector(fixture.State().offset, {-100.0f, 100.0f});
    const Vector2 before = fixture.GetContentPoint();

    fixture.BeginDrag(-30.0f, 50.0f);
    CheckVector(fixture.State().offset, {-100.0f, 100.0f});
    fixture.MoveBy(-30.0f, 50.0f);
    CheckVector(fixture.State().offset, {-130.0f, 150.0f});
    CheckVector(fixture.GetContentPoint(), {before.x - 30.0f, before.y + 50.0f});
}

TEST_CASE("ui scroll: canvas scale is applied")
{
    ScrollFixture fixture({.has_scale_two = true});
    fixture.Drag(0.0f, 50.0f);
    CheckVector(fixture.State().offset, {0.0f, 25.0f});
}

TEST_CASE("ui scroll: drag uses the viewport space")
{
    ScrollFixture fixture;
    const Entity viewport =
        fixture.ui.MakeImage(*fixture.scroll, {.size_delta = {200.0f, 200.0f}}, {.local_scale = {2.0f, 2.0f, 1.0f}});
    const Entity content = fixture.ui.MakeImage(viewport, TopLeftRect({200.0f, 600.0f}));
    fixture.Settings().viewport = {viewport.GetGuid()};
    fixture.Settings().content = {content.GetGuid()};
    fixture.RunFrame();
    CHECK(fixture.State().view_entity == viewport.GetGuid());

    fixture.Drag(0.0f, 50.0f);
    CheckVector(fixture.State().offset, {0.0f, 25.0f});
    fixture.Release();
    CHECK(fixture.State().view_entity == viewport.GetGuid());

    fixture.Settings().viewport = {};
    fixture.RunFrame();
    CHECK(fixture.State().view_entity == fixture.scroll->GetGuid());
    CHECK(fixture.State().has_bounds);

    fixture.Settings().content = {};
    fixture.RunFrame();
    CHECK(fixture.State().view_entity == Guid{});
    CHECK_FALSE(fixture.State().has_bounds);
}

TEST_CASE("ui scroll: disabled axis does not move")
{
    for (const bool is_horizontal : {false, true})
    {
        CAPTURE(is_horizontal);
        ScrollFixture fixture({.content_size = {600.0f, 600.0f}});
        fixture.Settings().horizontal = is_horizontal;
        fixture.Settings().vertical = !is_horizontal;
        fixture.Drag(-30.0f, 50.0f);
        CheckVector(fixture.State().offset, is_horizontal ? Vector2{-30.0f, 0.0f} : Vector2{0.0f, 50.0f});
    }
}

TEST_CASE("ui scroll: disabled axis outside the view stays")
{
    for (const ScrollMovementType movement : {ScrollMovementType::Elastic, ScrollMovementType::Clamped})
    {
        for (const bool is_horizontal : {false, true})
        {
            CAPTURE(is_horizontal);
            ScrollFixture fixture({.content_size = {600.0f, 600.0f},
                                   .content_position = is_horizontal ? Vector2{0.0f, -50.0f} : Vector2{50.0f, 0.0f},
                                   .movement = movement,
                                   .horizontal = is_horizontal,
                                   .vertical = !is_horizontal});
            const auto check_disabled_axis = [&]() {
                const ScrollRectState& state = fixture.State();
                CHECK((is_horizontal ? state.offset.y : state.offset.x) == 0.0f);
                CHECK((is_horizontal ? state.velocity.y : state.velocity.x) == 0.0f);
            };
            for (int frame = 0; frame < 3; ++frame)
            {
                fixture.RunFrame();
                check_disabled_axis();
            }
            fixture.Drag(30.0f, 30.0f);
            check_disabled_axis();
            fixture.Release();
            for (int frame = 0; frame < 3; ++frame)
            {
                fixture.RunFrame();
                check_disabled_axis();
            }
        }
    }
}

TEST_CASE("ui scroll: clamped stops at the ends")
{
    ScrollFixture fixture;
    fixture.Drag(0.0f, 500.0f);
    CheckVector(fixture.State().offset, {0.0f, 400.0f});
    fixture.MoveBy(0.0f, -900.0f);
    CheckVector(fixture.State().offset, {0.0f, 0.0f});
}

TEST_CASE("ui scroll: elastic resists and returns")
{
    ScrollFixture fixture({.movement = ScrollMovementType::Elastic, .delta_seconds = 0.05f});
    fixture.Drag(0.0f, -100.0f);
    CHECK(IsNear(fixture.State().offset.y, -43.1373f));
    fixture.Release();
    CHECK(IsNear(fixture.State().offset.y, -31.7770f));
    for (const float expected : {-17.5563f, -8.6219f, -3.9696f})
    {
        fixture.RunFrame();
        CAPTURE(fixture.State().offset.y);
        CHECK(IsNear(fixture.State().offset.y, expected));
    }
}

TEST_CASE("ui scroll: elastic settles at the end")
{
    ScrollFixture fixture({.movement = ScrollMovementType::Elastic, .delta_seconds = 0.05f});
    fixture.Drag(0.0f, -100.0f);
    fixture.Release();
    for (int frame = 0; frame < 43; ++frame)
    {
        fixture.RunFrame();
        CHECK(fixture.State().offset.y <= 0.01f);
    }
    CheckVector(fixture.State().offset, {0.0f, 0.0f});
    CHECK(fixture.State().velocity == Vector2{});
}

TEST_CASE("ui scroll: unrestricted ignores the ends")
{
    ScrollFixture fixture({.movement = ScrollMovementType::Unrestricted});
    fixture.Drag(0.0f, -300.0f);
    CheckVector(fixture.State().offset, {0.0f, -300.0f});
    fixture.Release();
    fixture.RunFrames(2);
    CheckVector(fixture.State().offset, {0.0f, -300.0f});
}

TEST_CASE("ui scroll: inertia decays")
{
    ScrollFixture fixture({.inertia = true});
    Flick(fixture);
    CHECK(IsNear(fixture.State().velocity.y, 163.7055f));
    CHECK(IsNear(fixture.State().offset.y, 36.3706f));
    fixture.RunFrame();
    CHECK(IsNear(fixture.State().velocity.y, 133.9975f));
    CHECK(IsNear(fixture.State().offset.y, 49.7703f));
    fixture.RunFrame();
    CHECK(IsNear(fixture.State().velocity.y, 109.6807f));
    CHECK(IsNear(fixture.State().offset.y, 60.7384f));
}

TEST_CASE("ui scroll: inertia stops and time scale does not matter")
{
    std::vector<Vector2> offsets;
    for (const float time_scale : {1.0f, 0.0f})
    {
        CAPTURE(time_scale);
        ScrollFixture fixture({.inertia = true});
        fixture.runner->GetGameClock().SetTimeScale(time_scale);
        Flick(fixture);
        // 離したフレームが 1 回目。
        for (size_t count = 1; count <= 30; ++count)
        {
            CAPTURE(count);
            CHECK((fixture.State().velocity.y == 0.0f) == (count >= 27));
            if (time_scale == 1.0f)
            {
                offsets.push_back(fixture.State().offset);
            }
            else
            {
                CHECK(fixture.State().offset == offsets[count - 1]);
            }
            fixture.RunFrame();
        }
    }
}

TEST_CASE("ui scroll: press stops the inertia")
{
    ScrollFixture fixture({.inertia = true});
    Flick(fixture);
    const Vector2 before = fixture.State().offset;
    fixture.Press();
    CHECK(fixture.State().velocity == Vector2{});
    CHECK(fixture.State().offset == before);
}

TEST_CASE("ui scroll: wheel follows the sensitivity")
{
    SUBCASE("vertical")
    {
        ScrollFixture fixture;
        fixture.Settings().scroll_sensitivity = 25.0f;
        fixture.MoveTo(200.0f, 200.0f);
        fixture.Wheel(-1.0f);
        CheckVector(fixture.State().offset, {0.0f, 25.0f});
        CHECK(fixture.State().is_scrolling);
        fixture.RunFrame();
        CheckVector(fixture.State().offset, {0.0f, 25.0f});
        CHECK_FALSE(fixture.State().is_scrolling);
    }
    SUBCASE("horizontal only")
    {
        ScrollFixture fixture({.content_size = {600.0f, 600.0f}});
        fixture.Settings().scroll_sensitivity = 25.0f;
        fixture.Settings().vertical = false;
        fixture.MoveTo(200.0f, 200.0f);
        fixture.Wheel(-1.0f);
        CheckVector(fixture.State().offset, {0.0f, 0.0f});
        fixture.Wheel(1.0f);
        CheckVector(fixture.State().offset, {-25.0f, 0.0f});
    }
}

TEST_CASE("ui scroll: wheel kept by the script does not scroll")
{
    ScrollFixture fixture;
    fixture.Settings().scroll_sensitivity = 25.0f;
    fixture.Inject({{.type = InputEventType::MouseDown, .button = MouseButton::Right}});
    fixture.RunFrame();
    fixture.MoveTo(200.0f, 200.0f);
    fixture.Wheel(-1.0f);
    CHECK(fixture.State().offset.y == 0.0f);
    CHECK(fixture.play_input.wheel_steps == -1.0f);

    fixture.Inject({{.type = InputEventType::MouseUp, .button = MouseButton::Right}});
    fixture.RunFrame();
    fixture.Wheel(-1.0f);
    CHECK(IsNear(fixture.State().offset.y, 25.0f));
    CHECK(fixture.play_input.wheel_steps == 0.0f);
}

TEST_CASE("ui scroll: wheel uses the nearest scroll rect")
{
    ScrollFixture fixture;
    fixture.Settings().scroll_sensitivity = 25.0f;
    // 画面の (150, 150) から (250, 250)。
    const Entity inner = fixture.ui.MakeImage(*fixture.content, TopLeftRect({100.0f, 100.0f}, {50.0f, -50.0f}));
    const Entity inner_content = fixture.ui.MakeImage(inner, TopLeftRect({100.0f, 300.0f}));
    inner.Add(ScrollRect{.content = {inner_content.GetGuid()},
                         .movement_type = ScrollMovementType::Clamped,
                         .inertia = false,
                         .scroll_sensitivity = 10.0f});
    const Entity slider = MakeSlider(fixture, inner_content, {50.0f, -80.0f}, {80.0f, 20.0f});
    fixture.RunFrame();

    fixture.MoveTo(200.0f, 170.0f);
    REQUIRE(fixture.play_input.ui_pointer.hit == inner_content.GetGuid());
    fixture.Wheel(-1.0f);
    CHECK(IsNear(inner.Read<ScrollRectState>().offset.y, 10.0f));
    CHECK(fixture.State().offset.y == 0.0f);

    fixture.MoveTo(200.0f, 220.0f);
    REQUIRE(fixture.play_input.ui_pointer.hit == slider.GetGuid());
    fixture.Wheel(-1.0f);
    CHECK(IsNear(inner.Read<ScrollRectState>().offset.y, 20.0f));
    CHECK(fixture.State().offset.y == 0.0f);
}

TEST_CASE("ui scroll: dragging cancels the button")
{
    ScrollFixture fixture;
    const Entity button = MakeButton(fixture);
    fixture.Press();
    CHECK(fixture.play_input.ui_pointer.pressed_selectable == button.GetGuid());
    fixture.MoveBy(0.0f, 20.0f);
    CHECK(fixture.play_input.ui_pointer.pressed_selectable == Guid{});
    CHECK(button.Read<SDEngine::Scene::SelectableState>().visual_state !=
          SDEngine::Scene::SelectableVisualState::Pressed);
    CHECK_FALSE(WasClicked(button));
    fixture.MoveBy(0.0f, 60.0f);
    CHECK_FALSE(WasClicked(button));
    fixture.Release();
    CHECK_FALSE(WasClicked(button));
    CheckVector(fixture.State().offset, {0.0f, 60.0f});
}

TEST_CASE("ui scroll: small movement still clicks")
{
    for (const Vector2 move : {Vector2{0.0f, 9.0f}, Vector2{6.0f, 7.0f}})
    {
        CAPTURE(move.x);
        ScrollFixture fixture;
        const Entity button = MakeButton(fixture);
        fixture.Press();
        fixture.MoveBy(move.x, move.y);
        fixture.Release();
        CHECK(WasClicked(button));
        CHECK(fixture.State().offset == Vector2{});
    }
}

TEST_CASE("ui scroll: ten pixels start the drag")
{
    for (const bool has_scale_two : {false, true})
    {
        CAPTURE(has_scale_two);
        ScrollFixture fixture({.has_scale_two = has_scale_two});
        const Entity button = MakeButton(fixture);
        fixture.Press();
        REQUIRE(fixture.play_input.ui_pointer.pressed_selectable == button.GetGuid());
        fixture.MoveBy(0.0f, 10.0f);
        fixture.MoveBy(0.0f, 5.0f);
        fixture.Release();
        CHECK_FALSE(WasClicked(button));
        CHECK(IsNear(fixture.State().offset.y, has_scale_two ? 2.5f : 5.0f));
    }
}

TEST_CASE("ui scroll: slider inside keeps its drag")
{
    struct Case
    {
        bool enabled;
        bool interactable;
        float offset_y;
    };
    for (const Case& item : {Case{true, true, 0.0f}, Case{true, false, 0.0f}, Case{false, true, 20.0f}})
    {
        CAPTURE(item.enabled);
        CAPTURE(item.interactable);
        ScrollFixture fixture;
        // 画面の (120, 190) から (280, 210)。つまみの中心は (120, 200)。
        const Entity slider = MakeSlider(fixture, *fixture.content, {100.0f, -100.0f}, {160.0f, 20.0f});
        fixture.RunFrame();
        slider.Get<Slider>().enabled = item.enabled;
        slider.Get<Slider>().interactable = item.interactable;
        fixture.Press(125.0f, 200.0f);
        REQUIRE(fixture.play_input.ui_pointer.hit == slider.Read<Slider>().handle_rect.guid);
        fixture.MoveBy(0.0f, 10.0f);
        fixture.MoveBy(20.0f, 20.0f);
        fixture.Release();
        const float value = slider.Read<Slider>().value;
        CHECK((value > 0.0f) == (item.enabled && item.interactable));
        CHECK(IsNear(fixture.State().offset.y, item.offset_y));
    }
}

TEST_CASE("ui scroll: content smaller than the view")
{
    struct Case
    {
        Vector2 view_size;
        Vector2 content_size;
    };
    constexpr Case CASES[] = {
        {{200.0f, 200.0f}, {100.0f, 100.0f}}, {{200.0f, 200.0f}, {0.0f, 0.0f}}, {{0.0f, 0.0f}, {100.0f, 100.0f}}};
    for (const Case& item : CASES)
    {
        for (const ScrollMovementType movement : ALL_MOVEMENTS)
        {
            CAPTURE(item.view_size.x);
            CAPTURE(item.content_size.x);
            CAPTURE(static_cast<uint32_t>(movement));
            ScrollFixture fixture(
                {.view_size = item.view_size, .content_size = item.content_size, .movement = movement});
            const bool has_view = item.view_size.x > 0.0f;
            const auto check_values = [&]() {
                const ScrollRectState& state = fixture.State();
                for (const Vector2 value : {state.offset, state.velocity, state.normalized_position,
                                            state.content_bounds.min, state.content_bounds.size})
                {
                    CHECK(std::isfinite(value.x));
                    CHECK(std::isfinite(value.y));
                }
                if (has_view && movement == ScrollMovementType::Clamped)
                {
                    CheckVector(state.offset, {0.0f, 0.0f});
                }
            };
            fixture.Press(210.0f, 210.0f);
            REQUIRE(fixture.State().is_pressed);
            fixture.MoveBy(0.0f, 10.0f);
            check_values();
            fixture.MoveBy(0.0f, 50.0f);
            check_values();
            fixture.Release();
            fixture.MoveTo(210.0f, 210.0f);
            fixture.Wheel(-1.0f);
            check_values();
            for (int frame = 0; frame < 10; ++frame)
            {
                fixture.RunFrame();
                check_values();
            }
            if (has_view && movement == ScrollMovementType::Elastic)
            {
                CheckVector(fixture.State().offset, {0.0f, 0.0f});
            }
        }
    }
}

TEST_CASE("ui scroll: rounding differences are not scrollable")
{
    struct Case
    {
        float height;
        float offset;
    };
    for (const Case& item : {Case{200.005f, 0.0f}, Case{200.02f, 0.02f}})
    {
        CAPTURE(item.height);
        ScrollFixture fixture({.content_size = {200.0f, item.height}});
        fixture.RunFrameWithPosition({0.0f, 0.0f});
        CHECK(IsNear(fixture.State().offset.y, item.offset, 0.001f));
        CHECK(IsNear(GetScrollPosition(*fixture.scroll).y, 0.0f, 0.001f));
    }
}

TEST_CASE("ui scroll: invalid values are safe")
{
    for (const float rate : {-1.0f, NOT_A_NUMBER, 2.0f})
    {
        CAPTURE(rate);
        ScrollFixture fixture({.inertia = true});
        fixture.Settings().deceleration_rate = rate;
        Flick(fixture);
        CHECK(IsNear(fixture.State().velocity.y, rate == 2.0f ? 200.0f : 0.0f));
        CHECK(IsNear(fixture.State().offset.y, rate == 2.0f ? 40.0f : 20.0f));
        const float saved = fixture.scroll->Read<ScrollRect>().deceleration_rate;
        CHECK((std::isnan(rate) ? std::isnan(saved) : saved == rate));
    }
    for (const float elasticity : {-1.0f, NOT_A_NUMBER})
    {
        CAPTURE(elasticity);
        ScrollFixture fixture({.movement = ScrollMovementType::Elastic, .delta_seconds = 0.05f});
        fixture.Settings().elasticity = elasticity;
        fixture.Drag(0.0f, -100.0f);
        fixture.Release();
        CheckVector(fixture.State().offset, {0.0f, 0.0f});
        const float saved = fixture.scroll->Read<ScrollRect>().elasticity;
        CHECK((std::isnan(elasticity) ? std::isnan(saved) : saved == elasticity));
    }
    for (const float sensitivity : {NOT_A_NUMBER, INFINITE_VALUE})
    {
        CAPTURE(sensitivity);
        ScrollFixture fixture;
        fixture.Settings().scroll_sensitivity = sensitivity;
        fixture.MoveTo(200.0f, 200.0f);
        fixture.Wheel(-1.0f);
        CHECK(fixture.State().offset == Vector2{});
        CHECK_FALSE(std::isfinite(fixture.scroll->Read<ScrollRect>().scroll_sensitivity));
    }
}

TEST_CASE("ui scroll: script reads and writes the position")
{
    ScrollFixture fixture;
    struct Case
    {
        float position;
        float offset;
    };
    for (const Case& item : {Case{1.0f, 0.0f}, Case{0.0f, 400.0f}, Case{0.25f, 300.0f}})
    {
        CAPTURE(item.position);
        fixture.RunFrameWithPosition({0.0f, item.position});
        CheckVector(fixture.State().offset, {0.0f, item.offset});
        CHECK(IsNear(GetScrollPosition(*fixture.scroll).y, item.position));
        CHECK(fixture.State().velocity == Vector2{});
    }
}

TEST_CASE("ui scroll: script write is used once")
{
    ScrollFixture fixture;
    fixture.RunFrameWithPosition({0.0f, 0.25f});
    CheckVector(fixture.State().offset, {0.0f, 300.0f});
    CHECK_FALSE(fixture.State().requested[0].has_value());
    CHECK_FALSE(fixture.State().requested[1].has_value());
    fixture.Drag(0.0f, 50.0f);
    CheckVector(fixture.State().offset, {0.0f, 350.0f});
}

TEST_CASE("ui scroll: script write is refused")
{
    SUBCASE("no state")
    {
        ScrollFixture fixture;
        const Entity removed = fixture.ui.MakeRect(*fixture.canvas);
        fixture.ui.scene.DestroyEntity(removed);
        CHECK_FALSE(SetScrollPosition(*fixture.canvas, {}));
        CHECK_FALSE(SetScrollPosition(removed, {}));
        CHECK(GetScrollPosition(*fixture.canvas) == Vector2{});
        CHECK(GetScrollPosition(removed) == Vector2{});
        CHECK_FALSE(SetScrollPosition(*fixture.scroll, {0.0f, NOT_A_NUMBER}));
        fixture.RunFrame();
        CHECK(fixture.State().offset == Vector2{});
    }
    SUBCASE("added in the same frame")
    {
        ScrollFixture fixture;
        const Entity added = fixture.ui.MakeRect(*fixture.canvas);
        std::vector<bool> results;
        fixture.script = [&]() {
            if (!added.Has<ScrollRect>())
            {
                added.Add(ScrollRect{});
            }
            results.push_back(SetScrollPosition(added, {}));
        };
        fixture.RunFrames(2);
        CHECK(results == std::vector<bool>{false, true});
    }
    SUBCASE("stopped")
    {
        ScrollFixture fixture;
        fixture.controller.SetState(PlayState::Stopped);
        fixture.RunFrame();
        CHECK(SetScrollPosition(*fixture.scroll, {}));
        fixture.RunFrame();
        CHECK(fixture.State().offset == Vector2{});
        fixture.controller.SetState(PlayState::Playing);
        fixture.RunFrames(2);
        CHECK(fixture.State().offset == Vector2{});
    }
}

TEST_CASE("ui scroll: position follows the content size")
{
    ScrollFixture fixture;
    fixture.content->Add(SDEngine::Scene::VerticalLayoutGroup{});
    fixture.content->Add(
        SDEngine::Scene::ContentSizeFitter{.vertical_fit = SDEngine::Scene::ContentFitMode::PreferredSize});
    const RectTransform row{.size_delta = {200.0f, 150.0f}};
    fixture.ui.MakeRect(*fixture.content, row);
    fixture.ui.MakeRect(*fixture.content, row);
    fixture.RunFrame();
    CHECK(IsNear(fixture.State().content_bounds.size.y, 300.0f));
    fixture.Drag(0.0f, 40.0f);
    fixture.Release();
    CHECK(IsNear(GetScrollPosition(*fixture.scroll).y, 0.6f));

    fixture.ui.MakeRect(*fixture.content, row);
    fixture.RunFrame();
    CHECK(IsNear(fixture.State().content_bounds.size.y, 450.0f));
    CheckVector(fixture.State().offset, {0.0f, 40.0f});
    CHECK(IsNear(GetScrollPosition(*fixture.scroll).y, 0.84f));
}

TEST_CASE("ui scroll: stop resets and pause keeps")
{
    ScrollFixture fixture({.inertia = true});
    fixture.Drag(0.0f, 20.0f);
    const auto check_kept = [&fixture]() {
        CheckVector(fixture.State().offset, {0.0f, 20.0f});
        CheckVector(fixture.State().velocity, {0.0f, 200.0f});
        CHECK(fixture.State().is_dragging);
    };
    check_kept();
    fixture.controller.SetState(PlayState::Paused);
    for (int frame = 0; frame < 3; ++frame)
    {
        fixture.RunFrame();
        check_kept();
    }
    fixture.controller.SetState(PlayState::Playing);
    fixture.delta_seconds = 0.0f;
    fixture.RunFrame();
    check_kept();

    fixture.controller.SetState(PlayState::Stopped);
    REQUIRE(SetScrollPosition(*fixture.scroll, {}));
    fixture.RunFrame();
    const ScrollRectState& state = fixture.State();
    CHECK(state.offset == Vector2{});
    CHECK(state.previous_offset == Vector2{});
    CHECK(state.velocity == Vector2{});
    CHECK_FALSE(state.requested[0].has_value());
    CHECK_FALSE(state.requested[1].has_value());
    CHECK(state.view_entity == fixture.scroll->GetGuid());
    CHECK_FALSE(state.is_scrolling);
    CheckReleased(state);
}

TEST_CASE("ui scroll: release while paused ends the drag")
{
    for (const bool is_released : {true, false})
    {
        CAPTURE(is_released);
        ScrollFixture fixture;
        fixture.Drag(0.0f, 20.0f);
        fixture.controller.SetState(PlayState::Paused);
        fixture.RunFrame();
        if (is_released)
        {
            fixture.Release();
        }
        fixture.controller.SetState(PlayState::Playing);
        fixture.MoveBy(0.0f, 30.0f);
        CHECK(fixture.State().is_dragging != is_released);
        CheckVector(fixture.State().offset, {0.0f, is_released ? 20.0f : 50.0f});
    }
}

TEST_CASE("ui scroll: focus loss ends the drag")
{
    enum class Kind
    {
        Dragging,
        Pressed,
        Paused,
    };
    for (const Kind kind : {Kind::Dragging, Kind::Pressed, Kind::Paused})
    {
        CAPTURE(static_cast<int>(kind));
        ScrollFixture fixture;
        if (kind == Kind::Pressed)
        {
            fixture.Press();
            fixture.MoveBy(0.0f, 5.0f);
            REQUIRE(fixture.State().is_pressed);
        }
        else
        {
            fixture.Drag(0.0f, 20.0f);
        }
        if (kind == Kind::Paused)
        {
            fixture.controller.SetState(PlayState::Paused);
            fixture.RunFrame();
            REQUIRE(fixture.State().is_dragging);
        }
        fixture.Inject({{.type = InputEventType::FocusLost}});
        fixture.RunFrame();
        CheckReleased(fixture.State());

        fixture.Inject({{.type = InputEventType::FocusGained}});
        fixture.controller.SetState(PlayState::Playing);
        fixture.MoveBy(0.0f, 30.0f);
        CheckReleased(fixture.State());
        CheckVector(fixture.State().offset, {0.0f, kind == Kind::Pressed ? 0.0f : 20.0f});
    }
}

TEST_CASE("ui scroll: disabled scroll rect keeps the offset")
{
    const auto run_disabled = [](ScrollFixture& fixture, const std::function<void()>& disable) {
        const Vector2 offset = fixture.State().offset;
        const Vector2 point = fixture.GetContentPoint();
        REQUIRE(offset.y != 0.0f);
        REQUIRE(fixture.State().velocity.y != 0.0f);
        disable();
        for (int frame = 0; frame < 3; ++frame)
        {
            fixture.RunFrame();
            CHECK(fixture.State().offset == offset);
            CHECK(fixture.GetContentPoint() == point);
            CHECK(fixture.State().velocity == Vector2{});
        }
    };
    SUBCASE("disabled")
    {
        ScrollFixture fixture({.inertia = true});
        Flick(fixture);
        run_disabled(fixture, [&]() { fixture.Settings().enabled = false; });
        const Vector2 offset = fixture.State().offset;
        fixture.MoveTo(200.0f, 200.0f);
        fixture.Wheel(-1.0f);
        fixture.Press();
        fixture.MoveBy(0.0f, 10.0f);
        fixture.MoveBy(0.0f, 30.0f);
        fixture.Release();
        CHECK(fixture.State().offset == offset);
        fixture.RunFrameWithPosition({});
        CheckVector(fixture.State().offset, {0.0f, 400.0f});
    }
    SUBCASE("inactive")
    {
        ScrollFixture fixture({.inertia = true});
        Flick(fixture);
        run_disabled(fixture, [&]() { fixture.scroll->Get<EntityInfo>().is_active = false; });
    }
    SUBCASE("while returning")
    {
        ScrollFixture fixture({.movement = ScrollMovementType::Elastic, .delta_seconds = 0.05f});
        fixture.Drag(0.0f, -100.0f);
        fixture.Release();
        run_disabled(fixture, [&]() { fixture.Settings().enabled = false; });
    }
}

TEST_CASE("ui scroll: state follows the scroll rect")
{
    ScrollFixture fixture({.passes_input = false});
    const Entity second = fixture.ui.MakeRect(*fixture.canvas);
    second.Add(ScrollRect{.enabled = false});
    fixture.RunFrame();
    CHECK(fixture.scroll->Has<ScrollRectState>());
    CHECK(second.Has<ScrollRectState>());

    fixture.scroll->Remove<ScrollRect>();
    fixture.RunFrame();
    CHECK_FALSE(fixture.scroll->Has<ScrollRectState>());
    CHECK(second.Has<ScrollRectState>());
}

TEST_CASE("ui scroll: saved values are unchanged")
{
    ScrollFixture fixture;
    const RectTransform before = fixture.content->Read<RectTransform>();
    const auto digest = SDEngine::Scene::ComputeSceneDigest(fixture.ui.scene);
    fixture.Drag(0.0f, 50.0f);
    fixture.Release();
    REQUIRE(IsNear(fixture.State().offset.y, 50.0f));
    CHECK(fixture.content->Read<RectTransform>().anchored_position == before.anchored_position);
    CHECK(fixture.content->Read<RectTransform>().size_delta == before.size_delta);
    CHECK(SDEngine::Scene::ComputeSceneDigest(fixture.ui.scene) == digest);
}

TEST_CASE("ui scroll: missing references are safe")
{
    for (const bool is_viewport : {false, true})
    {
        for (int kind = 0; kind < 3; ++kind)
        {
            CAPTURE(is_viewport);
            CAPTURE(kind);
            ScrollFixture fixture;
            Guid target;
            if (kind > 0)
            {
                const Entity other = fixture.ui.MakeRect(*fixture.canvas);
                target = other.GetGuid();
                if (kind == 1)
                {
                    fixture.ui.scene.DestroyEntity(other);
                }
            }
            (is_viewport ? fixture.Settings().viewport : fixture.Settings().content) = {target};
            fixture.RunFrame();
            fixture.Press();
            fixture.MoveBy(0.0f, 10.0f);
            fixture.MoveBy(0.0f, 50.0f);
            CHECK(fixture.State().has_bounds == is_viewport);
            CHECK(fixture.State().view_entity == (is_viewport ? fixture.scroll->GetGuid() : Guid{}));
            CheckVector(fixture.State().offset, {0.0f, is_viewport ? 50.0f : 0.0f});
        }
    }
}

TEST_CASE("ui scroll: content on the viewport is not used")
{
    for (const bool is_parent : {false, true})
    {
        CAPTURE(is_parent);
        ScrollFixture fixture;
        fixture.RunFrame();
        const Entity viewport = fixture.ui.MakeImage(*fixture.content, TopLeftRect({200.0f, 200.0f}));
        fixture.Settings().viewport = {viewport.GetGuid()};
        fixture.Settings().content = {is_parent ? fixture.content->GetGuid() : viewport.GetGuid()};
        const WarningCapture warnings;
        fixture.RunFrames(3);
        fixture.Press();
        fixture.MoveBy(0.0f, 10.0f);
        fixture.MoveBy(0.0f, 50.0f);
        fixture.Release();
        fixture.Wheel(-1.0f);
        fixture.RunFrameWithPosition({});
        CHECK(fixture.State().offset == Vector2{});
        CHECK_FALSE(fixture.State().has_bounds);
        CHECK(warnings.count == 1);
    }
}

TEST_CASE("ui scroll: viewport and content can be siblings")
{
    for (const bool is_sibling : {true, false})
    {
        CAPTURE(is_sibling);
        ScrollFixture fixture({.view_size = {300.0f, 300.0f}});
        const Entity viewport = fixture.ui.MakeImage(*fixture.scroll, TopLeftRect({200.0f, 200.0f}));
        const Entity content =
            fixture.ui.MakeImage(is_sibling ? *fixture.scroll : viewport, TopLeftRect({200.0f, 600.0f}));
        fixture.Settings().viewport = {viewport.GetGuid()};
        fixture.Settings().content = {content.GetGuid()};
        fixture.RunFrameWithPosition({});
        CheckVector(fixture.State().offset, {0.0f, 400.0f});
    }
}

TEST_CASE("ui scroll: steady frame does not allocate")
{
    ScrollFixture fixture({.inertia = true});
    Flick(fixture);
    fixture.RunFrames(40);
    REQUIRE(fixture.State().velocity == Vector2{});
    const uint64_t layout_id = fixture.content->Read<UiLayoutResult>().layout_id;
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    fixture.RunFrame();
    CHECK(SDEngine::Tests::GetThreadAllocationCount() == before);
    CHECK(fixture.content->Read<UiLayoutResult>().layout_id == layout_id);
}

TEST_CASE("ui components: scroll rect round trip")
{
    SDEngine::Scene::Scene scene;
    const Guid guid = TestGuid(1);
    const Entity entity = *scene.CreateEntity(guid);
    // 参照の先も、シーンに置く。
    for (const Entity& target : {entity, *scene.CreateEntity(TestGuid(2)), *scene.CreateEntity(TestGuid(3))})
    {
        target.Add(EntityInfo{.name = "scroll"});
        target.Add(Transform{});
        target.Add(RectTransform{});
    }
    const ScrollRect scroll{.enabled = false,
                            .content = {TestGuid(2)},
                            .viewport = {TestGuid(3)},
                            .horizontal = false,
                            .vertical = false,
                            .movement_type = ScrollMovementType::Clamped,
                            .elasticity = 0.25f,
                            .inertia = false,
                            .deceleration_rate = 0.5f,
                            .scroll_sensitivity = -3.0f};
    entity.Add(scroll);

    const auto text = SDEngine::Scene::WriteSceneYaml(scene);
    REQUIRE(text.has_value());
    CAPTURE(*text);
    for (const char* name :
         {"ScrollRect", "m_Enabled:", "m_Content:", "m_Viewport:", "m_Horizontal:", "m_Vertical:", "m_MovementType:",
          "m_Elasticity:", "m_Inertia:", "m_DecelerationRate:", "m_ScrollSensitivity:"})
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
    REQUIRE(loaded_entity->Has<ScrollRect>());
    const ScrollRect& actual = loaded_entity->Read<ScrollRect>();
    CHECK(actual.enabled == scroll.enabled);
    CHECK(actual.content.guid == scroll.content.guid);
    CHECK(actual.viewport.guid == scroll.viewport.guid);
    CHECK(actual.horizontal == scroll.horizontal);
    CHECK(actual.vertical == scroll.vertical);
    CHECK(actual.movement_type == scroll.movement_type);
    CHECK(actual.elasticity == scroll.elasticity);
    CHECK(actual.inertia == scroll.inertia);
    CHECK(actual.deceleration_rate == scroll.deceleration_rate);
    CHECK(actual.scroll_sensitivity == scroll.scroll_sensitivity);
}
