#include <algorithm>
#include <cmath>
#include <functional>
#include <initializer_list>
#include <memory>
#include <numbers>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "Common/TestGuid.h"
#include "Core/Log.h"
#include "Core/TaskScheduler.h"
#include "EditorLink/UiRectDrag.h"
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
#include "Scene/UI/ScrollRect.h"
#include "Scene/UI/ScrollRectState.h"
#include "Scene/UI/Scrollbar.h"
#include "Scene/UI/SelectableState.h"
#include "Scene/UI/SliderMath.h"

// Scrollbar の操作、つまみの位置、Scroll Rect とのつながり。
// 入力は InputCollector に入れ、登録されたシステムをランタイムと同じ SystemRunner で 1 フレームずつ回す。
namespace
{
    using SDEngine::FrameTiming;
    using SDEngine::Guid;
    using SDEngine::InputEvent;
    using SDEngine::InputEventType;
    using SDEngine::MouseButton;
    using SDEngine::Vector2;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::EntityInfo;
    using SDEngine::Scene::PlayState;
    using SDEngine::Scene::RectTransform;
    using SDEngine::Scene::Scrollbar;
    using SDEngine::Scene::ScrollbarState;
    using SDEngine::Scene::ScrollMovementType;
    using SDEngine::Scene::ScrollRect;
    using SDEngine::Scene::ScrollRectState;
    using SDEngine::Scene::SetScrollPosition;
    using SDEngine::Scene::SliderDirection;
    using SDEngine::Scene::SystemDesc;
    using SDEngine::Scene::Transform;
    using SDEngine::Scene::UiLayoutResult;
    using SDEngine::Scene::WasChangedByUser;
    using SDEngine::Tests::TestGuid;

    constexpr Vector2 TOP_LEFT{0.0f, 1.0f};
    constexpr float BAR_LENGTH = 200.0f;
    constexpr float BAR_WIDTH = 20.0f;
    constexpr float SCREEN_SIZE = 400.0f;
    constexpr SliderDirection ALL_DIRECTIONS[] = {SliderDirection::LeftToRight, SliderDirection::RightToLeft,
                                                  SliderDirection::BottomToTop, SliderDirection::TopToBottom};
    // 警告の種類ごとの言葉。
    constexpr const char* SHARED_WARNING = "1 つの Scroll Rect";
    constexpr const char* OTHER_CANVAS_WARNING = "同じ Canvas";
    constexpr const char* HANDLE_WARNING = "Handle Rect";

    void CheckNear(float value, float expected, float tolerance = 0.01f)
    {
        CAPTURE(value);
        CAPTURE(expected);
        CHECK(std::abs(value - expected) <= tolerance);
    }

    // 値の誤差は、長さの誤差（0.01）より小さく見る。
    void CheckValue(Entity bar, float expected)
    {
        CheckNear(bar.Read<Scrollbar>().value, expected, 0.0005f);
    }

    RectTransform TopLeftRect(Vector2 size)
    {
        return {.anchor_min = TOP_LEFT, .anchor_max = TOP_LEFT, .size_delta = size, .pivot = TOP_LEFT};
    }

    // 親いっぱい。
    RectTransform StretchedRect(Vector2 size_delta = {})
    {
        return {.anchor_min = {0.0f, 0.0f}, .anchor_max = {1.0f, 1.0f}, .size_delta = size_delta};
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
                      this->messages.emplace_back(entry.message);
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

        [[nodiscard]] int64_t Count(const char* text) const
        {
            return std::ranges::count_if(
                this->messages, [text](const std::string& message) { return message.find(text) != std::string::npos; });
        }

        std::vector<std::string> messages;
        SDEngine::LogSinkHandle handle;
    };

    struct BarOptions
    {
        SliderDirection direction = SliderDirection::LeftToRight;
        float value = 0.0f;
        float size = 0.25f;
        Vector2 position;
        SDEngine::Quaternion rotation;
        // あれば、棒とつまみのあいだに、この Size Delta の容器を挟む。
        std::optional<Vector2> container_delta;
        Vector2 handle_delta;
    };

    struct FixtureOptions
    {
        Vector2 content_size{200.0f, 800.0f};
        ScrollMovementType movement = ScrollMovementType::Clamped;
        bool has_scroll = true;
        // 真なら、縦と横の棒を作って Scroll Rect につなぐ。
        bool has_vertical_bar = true;
        bool has_horizontal_bar = false;
        // 真なら、UI の 1 単位が 2 px。
        bool has_scale_two = false;
        bool passes_input = true;
        PlayState play_state = PlayState::Playing;
        std::optional<Vector2> vertical_container_delta;
    };

    // 画面は 400 × 400。Scroll Rect は中心の 200 × 200 で、棒は右の外と下の外。
    struct ScrollbarFixture
    {
        explicit ScrollbarFixture(const FixtureOptions& options = {}) : passes_input(options.passes_input)
        {
            std::vector<SystemDesc> table;
            for (const char* name : {"PlayInputSystem", "UiPointerSystem", "UiScrollSystem", "UiSelectableSystem",
                                     "UiSliderSystem", "UiScrollbarSystem", "UiSliderVisualSystem", "UiLayoutSystem"})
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
            this->controller.SetState(options.play_state);
            this->ui.scene.SetUiScreenSize({400, 400});
            this->canvas = this->ui.MakeCanvas();
            if (options.has_scale_two)
            {
                this->canvas->Add(SDEngine::Scene::CanvasScaler{
                    .ui_scale_mode = SDEngine::Scene::CanvasScaleMode::ScaleWithScreenSize,
                    .reference_resolution = {200.0f, 200.0f}});
            }
            if (options.has_scroll)
            {
                this->MakeScroll(options);
            }
            this->Inject({{.type = InputEventType::FocusGained}});
            this->MoveTo(10.0f, 10.0f);
        }

        void MakeScroll(const FixtureOptions& options)
        {
            this->scroll = this->ui.MakeImage(*this->canvas, {.size_delta = {200.0f, 200.0f}});
            this->content = this->ui.MakeImage(*this->scroll, TopLeftRect(options.content_size));
            ScrollRect settings{
                .content = {this->content->GetGuid()}, .movement_type = options.movement, .inertia = false};
            if (options.has_vertical_bar)
            {
                this->bar = this->MakeVerticalBar({.container_delta = options.vertical_container_delta});
                settings.vertical_scrollbar = {this->bar->GetGuid()};
            }
            if (options.has_horizontal_bar)
            {
                this->horizontal_bar = this->MakeBar(*this->scroll, {.position = {0.0f, -110.0f}});
                settings.horizontal_scrollbar = {this->horizontal_bar->GetGuid()};
            }
            this->scroll->Add(settings);
        }

        // 中心が、parent の中心から position の所に来る棒。
        Entity MakeBar(Entity parent, const BarOptions& options)
        {
            const bool is_vertical = SDEngine::Scene::IsVertical(options.direction);
            const Entity entity = this->ui.MakeImage(
                parent,
                {.anchored_position = options.position,
                 .size_delta = is_vertical ? Vector2{BAR_WIDTH, BAR_LENGTH} : Vector2{BAR_LENGTH, BAR_WIDTH}},
                {.local_rotation = options.rotation});
            const Entity container =
                options.container_delta ? this->ui.MakeRect(entity, StretchedRect(*options.container_delta)) : entity;
            Scrollbar scrollbar;
            scrollbar.handle_rect = {this->ui.MakeImage(container, {.size_delta = options.handle_delta}).GetGuid()};
            scrollbar.direction = options.direction;
            scrollbar.value = options.value;
            scrollbar.size = options.size;
            entity.Add(scrollbar);
            return entity;
        }

        // Scroll Rect の子の、縦の棒。
        Entity MakeVerticalBar(BarOptions options = {})
        {
            options.direction = SliderDirection::BottomToTop;
            options.position = {110.0f, 0.0f};
            return this->MakeBar(*this->scroll, options);
        }

        // つながっていない棒。1 フレーム回す。
        Entity MakeFreeBar(const BarOptions& options = {})
        {
            const Entity entity = this->MakeBar(*this->canvas, options);
            this->RunFrame();
            return entity;
        }

        void Inject(std::initializer_list<InputEvent> events)
        {
            this->play_input.collector.Collect(events);
        }

        void RunFrame()
        {
            this->scheduler.BeginFrame();
            constexpr float DELTA_SECONDS = 0.1f;
            if (!this->passes_input)
            {
                this->runner->Run(this->ui.scene, SDEngine::Scene::FrameAdvance{.run_play_only = true}, DELTA_SECONDS);
                return;
            }
            this->play_input.play_state = this->controller.GetState();
            this->runner->Run(this->ui.scene, this->controller.BeginFrame(), DELTA_SECONDS, &this->play_input);
        }

        void RunFrames(uint32_t count)
        {
            for (uint32_t frame = 0; frame < count; ++frame)
            {
                this->RunFrame();
            }
        }

        // 1 フレームだけ、スクリプトを動かす。
        void RunFrameWith(std::function<void()> action)
        {
            this->script = std::move(action);
            this->RunFrame();
            this->script = nullptr;
        }

        void RunFrameWithPosition(float vertical)
        {
            this->RunFrameWith([this, vertical]() { CHECK(SetScrollPosition(*this->scroll, {0.0f, vertical})); });
        }

        void RunFrameWithValue(Entity target, float value)
        {
            this->RunFrameWith([target, value]() { target.Get<Scrollbar>().value = value; });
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

        void Press(float x, float y)
        {
            this->Inject({{.type = InputEventType::MouseMove, .x = x, .y = y},
                          {.type = InputEventType::MouseDown, .button = MouseButton::Left}});
            this->cursor = {x, y};
            this->RunFrame();
        }

        // 棒の左の端か下の端から length の点を押す。UI の単位。
        void PressBar(Entity target, float length)
        {
            const UiLayoutResult& layout = target.Read<UiLayoutResult>();
            const bool is_vertical = SDEngine::Scene::IsVertical(target.Read<Scrollbar>().direction);
            const float offset = length - BAR_LENGTH * 0.5f;
            const Vector2 point{layout.world._41 + (is_vertical ? 0.0f : offset),
                                layout.world._42 + (is_vertical ? offset : 0.0f)};
            this->Press(point.x * layout.scale_factor, SCREEN_SIZE - point.y * layout.scale_factor);
        }

        void Release()
        {
            this->Inject({{.type = InputEventType::MouseUp, .button = MouseButton::Left}});
            this->RunFrame();
        }

        // 中身を押して 10 px でドラッグを始め、y だけ動かす。離さない。
        void DragContent(float y)
        {
            this->Press(200.0f, 200.0f);
            this->MoveBy(0.0f, std::copysign(10.0f, y));
            REQUIRE(this->State().is_dragging);
            this->MoveBy(0.0f, y);
        }

        [[nodiscard]] Entity GetHandle(Entity target)
        {
            const auto handle = this->ui.scene.FindEntity(target.Read<Scrollbar>().handle_rect.guid);
            REQUIRE(handle.has_value());
            return *handle;
        }

        // つまみの範囲を、棒の左の端か下の端からの長さで比べる。
        void CheckHandle(Entity target, float min, float max)
        {
            const auto& bar_layout = target.Read<UiLayoutResult>();
            const auto& layout = this->GetHandle(target).Read<UiLayoutResult>();
            const bool is_vertical = SDEngine::Scene::IsVertical(target.Read<Scrollbar>().direction);
            const float start =
                is_vertical ? layout.world._42 + layout.rect.min.y - bar_layout.world._42 - bar_layout.rect.min.y
                            : layout.world._41 + layout.rect.min.x - bar_layout.world._41 - bar_layout.rect.min.x;
            CheckNear(start, min);
            CheckNear(start + (is_vertical ? layout.rect.size.y : layout.rect.size.x), max);
        }

        void CheckOffset(float y) const
        {
            CheckNear(this->State().offset.y, y);
        }

        [[nodiscard]] ScrollRect& Settings()
        {
            return this->scroll->Get<ScrollRect>();
        }

        [[nodiscard]] const ScrollRectState& State() const
        {
            return this->scroll->Read<ScrollRectState>();
        }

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
        // Scroll Rect につないだ縦の棒と横の棒。
        std::optional<Entity> bar;
        std::optional<Entity> horizontal_bar;
    };

    constexpr FixtureOptions WITHOUT_SCROLL{.has_scroll = false};
}

TEST_CASE("ui scrollbar: handle follows the scroll position")
{
    ScrollbarFixture fixture;
    fixture.RunFrameWithPosition(1.0f);
    fixture.CheckHandle(*fixture.bar, 150.0f, 200.0f);
    fixture.RunFrameWithPosition(0.5f);
    fixture.CheckHandle(*fixture.bar, 75.0f, 125.0f);
    fixture.RunFrameWithPosition(0.0f);
    fixture.CheckHandle(*fixture.bar, 0.0f, 50.0f);
}

TEST_CASE("ui scrollbar: directions")
{
    for (const SliderDirection direction : ALL_DIRECTIONS)
    {
        CAPTURE(static_cast<int>(direction));
        ScrollbarFixture fixture(WITHOUT_SCROLL);
        const Entity bar = fixture.MakeFreeBar({.direction = direction, .value = 0.25f, .size = 0.2f});
        const float start = SDEngine::Scene::IsReversed(direction) ? 120.0f : 40.0f;
        fixture.CheckHandle(bar, start, start + 40.0f);
    }
}

TEST_CASE("ui scrollbar: size shrinks past the end")
{
    ScrollbarFixture fixture({.movement = ScrollMovementType::Elastic});
    fixture.DragContent(-100.0f);
    fixture.CheckOffset(-43.1373f);
    CheckNear(fixture.bar->Read<ScrollbarState>().shown_size, 0.19608f, 0.0001f);
    CheckValue(*fixture.bar, 1.0f);
}

TEST_CASE("ui scrollbar: horizontal and vertical")
{
    ScrollbarFixture fixture({.content_size = {400.0f, 800.0f}, .has_horizontal_bar = true});
    CheckNear(fixture.horizontal_bar->Read<Scrollbar>().size, 0.5f, 0.0001f);
    CheckNear(fixture.bar->Read<Scrollbar>().size, 0.25f, 0.0001f);
    fixture.CheckHandle(*fixture.horizontal_bar, 0.0f, 100.0f);
    fixture.CheckHandle(*fixture.bar, 150.0f, 200.0f);
}

TEST_CASE("ui scrollbar: handle children follow")
{
    ScrollbarFixture fixture;
    const Entity handle = fixture.GetHandle(*fixture.bar);
    const Entity child = fixture.ui.MakeImage(handle, StretchedRect());
    fixture.RunFrameWithPosition(0.5f);
    fixture.CheckHandle(*fixture.bar, 75.0f, 125.0f);
    const UiLayoutResult& expected = handle.Read<UiLayoutResult>();
    const UiLayoutResult& actual = child.Read<UiLayoutResult>();
    CheckNear(actual.rect.size.x, expected.rect.size.x);
    CheckNear(actual.rect.size.y, expected.rect.size.y);
    CheckNear(actual.world._41 + actual.rect.min.x, expected.world._41 + expected.rect.min.x);
    CheckNear(actual.world._42 + actual.rect.min.y, expected.world._42 + expected.rect.min.y);
}

TEST_CASE("ui scrollbar: handle has no anchor handles in the Scene View")
{
    using SDEngine::EditorLink::IsUiHandleShown;
    using SDEngine::EditorLink::UiHandle;
    using SDEngine::Scene::UiDrivenFlags;
    ScrollbarFixture fixture;
    fixture.RunFrameWithPosition(0.5f);
    const UiDrivenFlags handle = fixture.GetHandle(*fixture.bar).Read<UiLayoutResult>().driven;
    CHECK(handle == UiDrivenFlags::Anchors);
    for (const UiHandle anchor : {UiHandle::AnchorMinMin, UiHandle::AnchorMaxMin, UiHandle::AnchorMinMax,
                                  UiHandle::AnchorMaxMax, UiHandle::AnchorAll})
    {
        CHECK_FALSE(IsUiHandleShown(anchor, handle));
    }
    for (const UiHandle shown : {UiHandle::TopRight, UiHandle::Top, UiHandle::Left, UiHandle::Inside})
    {
        CHECK(IsUiHandleShown(shown, handle));
    }
    // 棒は、どの部品も決めていない。
    const UiDrivenFlags bar = fixture.bar->Read<UiLayoutResult>().driven;
    CHECK(bar == UiDrivenFlags::None);
    CHECK(IsUiHandleShown(UiHandle::AnchorAll, bar));
}

TEST_CASE("ui scrollbar: dragging the handle moves the content")
{
    ScrollbarFixture fixture;
    fixture.PressBar(*fixture.bar, 175.0f);
    fixture.MoveBy(0.0f, -75.0f);
    CheckValue(*fixture.bar, 0.5f);
    CHECK(WasChangedByUser(*fixture.bar));
    fixture.CheckOffset(300.0f);
    fixture.CheckHandle(*fixture.bar, 75.0f, 125.0f);
}

TEST_CASE("ui scrollbar: pressing the handle does not jump")
{
    ScrollbarFixture fixture;
    fixture.RunFrameWithPosition(0.5f);
    const float before = fixture.bar->Read<Scrollbar>().value;
    fixture.PressBar(*fixture.bar, 120.0f);
    CHECK(fixture.bar->Read<Scrollbar>().value == before);
    CHECK_FALSE(WasChangedByUser(*fixture.bar));
    fixture.CheckOffset(300.0f);
}

TEST_CASE("ui scrollbar: dragging the content moves the handle")
{
    ScrollbarFixture fixture;
    fixture.DragContent(300.0f);
    fixture.CheckOffset(300.0f);
    fixture.CheckHandle(*fixture.bar, 75.0f, 125.0f);
    CheckValue(*fixture.bar, 0.5f);
}

TEST_CASE("ui scrollbar: script value moves the content")
{
    ScrollbarFixture fixture;
    fixture.RunFrameWithValue(*fixture.bar, 0.25f);
    fixture.CheckOffset(450.0f);
}

TEST_CASE("ui scrollbar: first frame keeps the content")
{
    ScrollbarFixture fixture;
    fixture.CheckOffset(0.0f);
    CheckValue(*fixture.bar, 1.0f);
}

TEST_CASE("ui scrollbar: content smaller than the view")
{
    for (const float size : {100.0f, 0.0f})
    {
        CAPTURE(size);
        ScrollbarFixture fixture({.content_size = {size, size}});
        fixture.CheckHandle(*fixture.bar, 0.0f, 200.0f);
        fixture.PressBar(*fixture.bar, 175.0f);
        fixture.MoveBy(0.0f, -75.0f);
        fixture.CheckHandle(*fixture.bar, 0.0f, 200.0f);
        CHECK(fixture.State().offset == Vector2{});
    }
}

TEST_CASE("ui scrollbar: works without a scroll rect")
{
    ScrollbarFixture fixture(WITHOUT_SCROLL);
    const Entity bar = fixture.MakeFreeBar();
    fixture.PressBar(bar, 25.0f);
    CheckValue(bar, 0.0f);
    fixture.MoveBy(75.0f, 0.0f);
    CheckValue(bar, 0.5f);
}

TEST_CASE("ui scrollbar: pressing outside centers the handle")
{
    ScrollbarFixture fixture(WITHOUT_SCROLL);
    const Entity bar = fixture.MakeFreeBar();
    fixture.PressBar(bar, 100.0f);
    CHECK(WasChangedByUser(bar));
    for (int frame = 0; frame < 4; ++frame)
    {
        CAPTURE(frame);
        CheckValue(bar, 0.5f);
        fixture.CheckHandle(bar, 75.0f, 125.0f);
        fixture.RunFrame();
    }
}

TEST_CASE("ui scrollbar: pressing near the end stops at the end")
{
    for (const bool is_end : {true, false})
    {
        CAPTURE(is_end);
        ScrollbarFixture fixture(WITHOUT_SCROLL);
        const Entity bar = fixture.MakeFreeBar({.value = is_end ? 0.0f : 1.0f});
        fixture.PressBar(bar, is_end ? 190.0f : 10.0f);
        CHECK(bar.Read<Scrollbar>().value == (is_end ? 1.0f : 0.0f));
        fixture.CheckHandle(bar, is_end ? 150.0f : 0.0f, is_end ? 200.0f : 50.0f);
    }
}

TEST_CASE("ui scrollbar: pressing outside follows the direction")
{
    for (const SliderDirection direction : ALL_DIRECTIONS)
    {
        CAPTURE(static_cast<int>(direction));
        const bool is_reversed = SDEngine::Scene::IsReversed(direction);
        ScrollbarFixture fixture(WITHOUT_SCROLL);
        const Entity bar = fixture.MakeFreeBar({.direction = direction, .value = is_reversed ? 0.0f : 1.0f});
        fixture.CheckHandle(bar, 150.0f, 200.0f);
        fixture.PressBar(bar, 60.0f);
        fixture.CheckHandle(bar, 35.0f, 85.0f);
        CheckValue(bar, is_reversed ? 0.7667f : 0.2333f);
    }
}

TEST_CASE("ui scrollbar: pressing outside moves the content")
{
    ScrollbarFixture fixture;
    fixture.PressBar(*fixture.bar, 100.0f);
    CheckValue(*fixture.bar, 0.5f);
    fixture.CheckOffset(300.0f);
}

TEST_CASE("ui scrollbar: drag continues after pressing outside")
{
    for (const bool is_end : {false, true})
    {
        CAPTURE(is_end);
        ScrollbarFixture fixture(WITHOUT_SCROLL);
        const Entity bar = fixture.MakeFreeBar();
        fixture.PressBar(bar, is_end ? 190.0f : 100.0f);
        fixture.MoveBy(is_end ? -30.0f : 30.0f, 0.0f);
        CheckValue(bar, is_end ? 0.8f : 0.7f);
    }
}

TEST_CASE("ui scrollbar: held press brings the handle back")
{
    ScrollbarFixture fixture(WITHOUT_SCROLL);
    const Entity bar = fixture.MakeFreeBar();
    fixture.PressBar(bar, 100.0f);
    fixture.RunFrameWithValue(bar, 0.0f);
    fixture.CheckHandle(bar, 0.0f, 50.0f);
    fixture.RunFrame();
    CheckValue(bar, 0.5f);

    fixture.Release();
    fixture.RunFrameWithValue(bar, 0.0f);
    fixture.CheckHandle(bar, 0.0f, 50.0f);
    fixture.RunFrame();
    CheckValue(bar, 0.0f);
}

TEST_CASE("ui scrollbar: one pixel starts the drag")
{
    ScrollbarFixture fixture(WITHOUT_SCROLL);
    const Entity bar = fixture.MakeFreeBar();
    fixture.PressBar(bar, 45.0f);
    fixture.MoveBy(3.0f, 0.0f);
    CheckValue(bar, 0.02f);
}

TEST_CASE("ui scrollbar: canvas scale is applied")
{
    ScrollbarFixture fixture({.has_scroll = false, .has_scale_two = true});
    const Entity bar = fixture.MakeFreeBar();
    fixture.PressBar(bar, 100.0f);
    CHECK(fixture.cursor.x == 200.0f);
    CheckValue(bar, 0.5f);
    fixture.MoveBy(60.0f, 0.0f);
    CheckValue(bar, 0.7f);
}

TEST_CASE("ui scrollbar: rotated bar")
{
    ScrollbarFixture fixture(WITHOUT_SCROLL);
    constexpr float HALF = std::numbers::sqrt2_v<float> * 0.5f;
    const Entity bar = fixture.MakeFreeBar({.rotation = {0.0f, 0.0f, HALF, HALF}});
    fixture.Press(200.0f, 160.0f);
    CheckValue(bar, 0.7667f);
    fixture.MoveBy(0.0f, -30.0f);
    CheckValue(bar, 0.5667f);
}

TEST_CASE("ui scrollbar: handle size delta is removed")
{
    ScrollbarFixture fixture(WITHOUT_SCROLL);
    const Entity bar = fixture.MakeFreeBar({.container_delta = Vector2{-20.0f, 0.0f}, .handle_delta = {20.0f, 0.0f}});
    fixture.PressBar(bar, 100.0f);
    CheckValue(bar, 0.5f);
    fixture.CheckHandle(bar, 67.5f, 132.5f);
    fixture.MoveBy(27.0f, 0.0f);
    CheckValue(bar, 0.7f);
}

TEST_CASE("ui scrollbar: holding still keeps the value")
{
    SUBCASE("handle is dragged")
    {
        ScrollbarFixture fixture;
        fixture.PressBar(*fixture.bar, 175.0f);
        fixture.MoveBy(0.0f, -37.0f);
        CheckValue(*fixture.bar, 0.7533f);
        CHECK(WasChangedByUser(*fixture.bar));
        const float value = fixture.bar->Read<Scrollbar>().value;
        for (int frame = 0; frame < 5; ++frame)
        {
            fixture.RunFrame();
            CHECK(fixture.bar->Read<Scrollbar>().value == value);
            CHECK_FALSE(WasChangedByUser(*fixture.bar));
        }
        fixture.RunFrameWithValue(*fixture.bar, 0.25f);
        for (int frame = 0; frame < 2; ++frame)
        {
            CheckValue(*fixture.bar, 0.25f);
            fixture.CheckOffset(450.0f);
            CHECK_FALSE(WasChangedByUser(*fixture.bar));
            fixture.RunFrame();
        }
        fixture.MoveBy(0.0f, -1.0f);
        CheckValue(*fixture.bar, 0.7467f);
        CHECK(WasChangedByUser(*fixture.bar));
    }
    SUBCASE("bar end is pressed")
    {
        ScrollbarFixture fixture({.vertical_container_delta = Vector2{0.0f, -20.0f}});
        fixture.RunFrameWithPosition(0.5f);
        fixture.PressBar(*fixture.bar, 198.0f);
        CHECK(fixture.bar->Read<Scrollbar>().value == 1.0f);
        CHECK(WasChangedByUser(*fixture.bar));
        for (int frame = 0; frame < 5; ++frame)
        {
            fixture.RunFrame();
            CHECK(fixture.bar->Read<Scrollbar>().value == 1.0f);
            CHECK_FALSE(WasChangedByUser(*fixture.bar));
        }
    }
}

TEST_CASE("ui scrollbar: position write wins")
{
    ScrollbarFixture fixture;
    fixture.RunFrameWith([&fixture]() {
        fixture.bar->Get<Scrollbar>().value = 0.25f;
        CHECK(SetScrollPosition(*fixture.scroll, {0.0f, 0.75f}));
    });
    for (int frame = 0; frame < 2; ++frame)
    {
        CAPTURE(frame);
        fixture.CheckOffset(150.0f);
        CheckValue(*fixture.bar, 0.75f);
        fixture.RunFrame();
    }
}

TEST_CASE("ui scrollbar: drag on the bar does not drag the content")
{
    struct Case
    {
        bool enabled;
        bool interactable;
        float offset;
        float value;
    };
    for (const Case& entry :
         {Case{true, true, 500.0f, 0.1667f}, {true, false, 300.0f, 0.5f}, {false, true, 260.0f, 0.5667f}})
    {
        CAPTURE(entry.enabled);
        CAPTURE(entry.interactable);
        ScrollbarFixture fixture;
        fixture.bar->Get<Scrollbar>().enabled = entry.enabled;
        fixture.bar->Get<Scrollbar>().interactable = entry.interactable;
        fixture.RunFrameWithPosition(0.5f);
        fixture.PressBar(*fixture.bar, 100.0f);
        fixture.MoveBy(0.0f, -10.0f);
        fixture.MoveBy(0.0f, -40.0f);
        fixture.Release();
        fixture.CheckOffset(entry.offset);
        CheckValue(*fixture.bar, entry.value);
    }
}

TEST_CASE("ui scrollbar: replay starts from the content")
{
    ScrollbarFixture fixture;
    fixture.RunFrameWithPosition(0.5f);
    CHECK(fixture.bar->Read<ScrollbarState>().applied_scroll_rect == fixture.scroll->GetGuid());
    fixture.controller.SetState(PlayState::Stopped);
    fixture.RunFrame();
    CHECK(fixture.bar->Read<ScrollbarState>().applied_scroll_rect == Guid{});
    fixture.bar->Get<Scrollbar>().value = 0.0f;
    fixture.controller.SetState(PlayState::Playing);
    fixture.RunFrame();
    fixture.CheckOffset(0.0f);
    CheckValue(*fixture.bar, 1.0f);
}

TEST_CASE("ui scrollbar: reference can be replaced")
{
    ScrollbarFixture fixture;
    const Entity first = *fixture.bar;
    fixture.RunFrameWithPosition(0.5f);
    CheckValue(first, 0.5f);
    const Entity second = fixture.MakeVerticalBar();
    fixture.Settings().vertical_scrollbar = {second.GetGuid()};
    fixture.RunFrame();
    fixture.CheckOffset(300.0f);
    CheckValue(second, 0.5f);
    first.Get<Scrollbar>().value = 0.0f;
    fixture.RunFrame();
    fixture.CheckOffset(300.0f);
    CheckValue(first, 0.0f);
    fixture.Settings().vertical_scrollbar = {first.GetGuid()};
    fixture.RunFrame();
    fixture.CheckOffset(300.0f);
    CheckValue(first, 0.5f);
}

TEST_CASE("ui scrollbar: paused value moves the content once")
{
    ScrollbarFixture fixture;
    fixture.controller.SetState(PlayState::Paused);
    fixture.bar->Get<Scrollbar>().value = 0.25f;
    for (int frame = 0; frame < 2; ++frame)
    {
        fixture.RunFrame();
        fixture.CheckOffset(450.0f);
    }
    fixture.controller.SetState(PlayState::Playing);
    fixture.DragContent(60.0f);
    fixture.CheckOffset(510.0f);
    CheckValue(*fixture.bar, 0.15f);
}

TEST_CASE("ui scrollbar: pause during a drag")
{
    for (const bool is_released : {false, true})
    {
        CAPTURE(is_released);
        ScrollbarFixture fixture;
        fixture.PressBar(*fixture.bar, 175.0f);
        fixture.MoveBy(0.0f, -30.0f);
        fixture.controller.SetState(PlayState::Paused);
        fixture.MoveBy(0.0f, -30.0f);
        for (int frame = 0; frame < 3; ++frame)
        {
            CheckValue(*fixture.bar, 0.8f);
            fixture.CheckOffset(120.0f);
            fixture.RunFrame();
        }
        if (is_released)
        {
            fixture.Release();
        }
        fixture.controller.SetState(PlayState::Playing);
        fixture.RunFrame();
        CheckValue(*fixture.bar, is_released ? 0.8f : 0.6f);
        fixture.CheckOffset(is_released ? 120.0f : 240.0f);
        CHECK(WasChangedByUser(*fixture.bar) != is_released);
    }
}

TEST_CASE("ui scrollbar: unusable references are not connected")
{
    enum class Kind
    {
        Empty,
        Destroyed,
        WithoutScrollbar,
        OtherCanvas,
        WithoutContent,
        DisabledScroll,
        DisabledAxis,
    };
    for (const Kind kind : {Kind::Empty, Kind::Destroyed, Kind::WithoutScrollbar, Kind::OtherCanvas,
                            Kind::WithoutContent, Kind::DisabledScroll, Kind::DisabledAxis})
    {
        CAPTURE(static_cast<int>(kind));
        ScrollbarFixture fixture({.has_vertical_bar = false});
        const Entity parent = kind == Kind::OtherCanvas ? fixture.ui.MakeCanvas() : *fixture.canvas;
        const Entity bar =
            fixture.MakeBar(parent, {.direction = SliderDirection::BottomToTop, .value = 0.5f, .size = 0.3f});
        Guid target = bar.GetGuid();
        if (kind == Kind::Empty)
        {
            target = Guid{};
        }
        else if (kind == Kind::Destroyed || kind == Kind::WithoutScrollbar)
        {
            const Entity other = fixture.ui.MakeRect(*fixture.canvas);
            target = other.GetGuid();
            if (kind == Kind::Destroyed)
            {
                fixture.ui.scene.DestroyEntity(other);
            }
        }
        ScrollRect& settings = fixture.Settings();
        settings.vertical_scrollbar = {target};
        settings.enabled = kind != Kind::DisabledScroll;
        settings.vertical = kind != Kind::DisabledAxis;
        if (kind == Kind::WithoutContent)
        {
            settings.content = {};
        }

        const WarningCapture warnings;
        const auto check = [&](float value, float start) {
            fixture.CheckOffset(0.0f);
            fixture.CheckHandle(bar, start, start + 60.0f);
            CHECK(bar.Read<Scrollbar>().value == value);
            CHECK(bar.Read<Scrollbar>().size == 0.3f);
        };
        fixture.RunFrames(3);
        check(0.5f, 70.0f);
        fixture.RunFrameWithValue(bar, 0.2f);
        check(0.2f, 28.0f);
        CHECK(warnings.messages.size() == (kind == Kind::OtherCanvas ? 1 : 0));
        CHECK(warnings.Count(OTHER_CANVAS_WARNING) == (kind == Kind::OtherCanvas ? 1 : 0));
        if (kind == Kind::WithoutContent)
        {
            fixture.Settings().content = {fixture.content->GetGuid()};
            fixture.RunFrame();
            CheckValue(bar, 1.0f);
            fixture.CheckOffset(0.0f);
        }
    }
}

TEST_CASE("ui scrollbar: shared scrollbar uses the first")
{
    SUBCASE("two scroll rects")
    {
        for (const bool has_outside_handle : {false, true})
        {
            CAPTURE(has_outside_handle);
            ScrollbarFixture fixture;
            const Entity second = fixture.ui.MakeImage(*fixture.canvas, {.size_delta = {200.0f, 200.0f}});
            const Entity content = fixture.ui.MakeImage(second, TopLeftRect({200.0f, 800.0f}));
            second.Add(ScrollRect{.content = {content.GetGuid()},
                                  .movement_type = ScrollMovementType::Clamped,
                                  .inertia = false,
                                  .vertical_scrollbar = {fixture.bar->GetGuid()}});
            if (has_outside_handle)
            {
                fixture.bar->Get<Scrollbar>().handle_rect = {second.GetGuid()};
            }
            const WarningCapture warnings;
            fixture.RunFrameWithPosition(0.5f);
            fixture.RunFrames(2);
            CheckValue(*fixture.bar, 0.5f);
            CHECK(warnings.Count(SHARED_WARNING) == 1);
            CHECK(warnings.Count(HANDLE_WARNING) == (has_outside_handle ? 1 : 0));
            fixture.RunFrameWithValue(*fixture.bar, 0.25f);
            fixture.CheckOffset(450.0f);
            CHECK(second.Read<ScrollRectState>().offset == Vector2{});
        }
    }
    SUBCASE("two axes")
    {
        ScrollbarFixture fixture({.content_size = {400.0f, 800.0f}});
        const WarningCapture warnings;
        fixture.Settings().horizontal_scrollbar = {fixture.bar->GetGuid()};
        fixture.RunFrames(3);
        CheckNear(fixture.bar->Read<Scrollbar>().size, 0.5f, 0.0001f);
        CHECK(warnings.Count(SHARED_WARNING) == 1);
        CHECK(warnings.messages.size() == 1);
    }
}

TEST_CASE("ui scrollbar: warnings are kept apart")
{
    ScrollbarFixture fixture({.content_size = {400.0f, 800.0f}});
    fixture.Settings().horizontal_scrollbar = {fixture.bar->GetGuid()};
    fixture.bar->Get<Scrollbar>().handle_rect = {fixture.ui.MakeRect(*fixture.canvas).GetGuid()};
    const WarningCapture warnings;
    fixture.RunFrames(3);
    CHECK(warnings.Count(SHARED_WARNING) == 1);
    CHECK(warnings.Count(HANDLE_WARNING) == 1);
    CHECK(warnings.messages.size() == 2);
}

TEST_CASE("ui scrollbar: disabled scrollbar keeps following")
{
    for (const bool is_inactive : {false, true})
    {
        CAPTURE(is_inactive);
        ScrollbarFixture fixture;
        if (is_inactive)
        {
            fixture.bar->Get<EntityInfo>().is_active = false;
        }
        else
        {
            fixture.bar->Get<Scrollbar>().enabled = false;
        }
        fixture.RunFrameWithPosition(0.5f);
        fixture.CheckHandle(*fixture.bar, 75.0f, 125.0f);
        CheckValue(*fixture.bar, 0.5f);
    }
}

TEST_CASE("ui scrollbar: state follows the scrollbar")
{
    ScrollbarFixture fixture({.has_scroll = false, .passes_input = false});
    const Entity first = fixture.MakeBar(*fixture.canvas, {.handle_delta = {30.0f, 10.0f}});
    const Entity second = fixture.MakeBar(*fixture.canvas, {});
    second.Get<Scrollbar>().enabled = false;
    fixture.RunFrame();
    CHECK(first.Has<ScrollbarState>());
    CHECK(second.Has<ScrollbarState>());

    const Entity handle = fixture.GetHandle(first);
    CheckNear(handle.Read<UiLayoutResult>().rect.size.x, 80.0f);
    first.Remove<Scrollbar>();
    fixture.RunFrame();
    CHECK_FALSE(first.Has<ScrollbarState>());
    CHECK(second.Has<ScrollbarState>());
    CHECK(handle.Read<UiLayoutResult>().rect.size == Vector2{30.0f, 10.0f});
    CheckNear(handle.Read<UiLayoutResult>().world._41, 200.0f);
}

TEST_CASE("ui scrollbar: size outside the range")
{
    for (const float size : {-0.5f, 1.5f})
    {
        CAPTURE(size);
        const bool is_small = size < 0.0f;
        ScrollbarFixture fixture(WITHOUT_SCROLL);
        const Entity bar = fixture.MakeFreeBar({.value = 0.5f, .size = size});
        fixture.CheckHandle(bar, is_small ? 100.0f : 0.0f, is_small ? 100.0f : 200.0f);
        fixture.PressBar(bar, 150.0f);
        CheckValue(bar, is_small ? 0.75f : 0.5f);
        CHECK(bar.Read<Scrollbar>().size == size);
    }
}

TEST_CASE("ui scrollbar: stopped scene is not written")
{
    ScrollbarFixture fixture({.play_state = PlayState::Stopped});
    fixture.bar->Get<Scrollbar>().value = 0.3f;
    fixture.bar->Get<Scrollbar>().size = 0.9f;
    const auto digest = SDEngine::Scene::ComputeSceneDigest(fixture.ui.scene);
    fixture.RunFrame();
    CHECK(fixture.bar->Read<Scrollbar>().value == 0.3f);
    CHECK(fixture.bar->Read<Scrollbar>().size == 0.9f);
    CHECK(SDEngine::Scene::ComputeSceneDigest(fixture.ui.scene) == digest);
    fixture.CheckHandle(*fixture.bar, 150.0f, 200.0f);
}

TEST_CASE("ui scrollbar: disabled and missing handle")
{
    enum class Kind
    {
        NotInteractable,
        Empty,
        Outside,
        Self,
    };
    for (const Kind kind : {Kind::NotInteractable, Kind::Empty, Kind::Outside, Kind::Self})
    {
        CAPTURE(static_cast<int>(kind));
        ScrollbarFixture fixture(WITHOUT_SCROLL);
        const Entity outside_parent = fixture.ui.MakeRect(*fixture.canvas);
        const Entity outside = fixture.ui.MakeRect(outside_parent);
        const Entity bar = fixture.MakeBar(*fixture.canvas, {});
        Scrollbar& settings = bar.Get<Scrollbar>();
        settings.interactable = kind != Kind::NotInteractable;
        if (kind != Kind::NotInteractable)
        {
            settings.handle_rect = {kind == Kind::Empty     ? Guid{}
                                    : kind == Kind::Outside ? outside.GetGuid()
                                                            : bar.GetGuid()};
        }
        const WarningCapture warnings;
        fixture.RunFrame();
        fixture.PressBar(bar, 150.0f);
        fixture.MoveBy(-50.0f, 0.0f);
        CHECK(bar.Read<Scrollbar>().value == 0.0f);
        CHECK_FALSE(WasChangedByUser(bar));
        const bool warns = kind == Kind::Outside || kind == Kind::Self;
        CHECK(warnings.Count(HANDLE_WARNING) == (warns ? 1 : 0));
        CHECK(warnings.messages.size() == (warns ? 1 : 0));
        CHECK(outside.Read<UiLayoutResult>().rect.size == Vector2{200.0f, 100.0f});
        CHECK(bar.Read<UiLayoutResult>().rect.size == Vector2{BAR_LENGTH, BAR_WIDTH});
    }
}

TEST_CASE("ui scrollbar: steady frame does not allocate")
{
    ScrollbarFixture fixture({.content_size = {400.0f, 800.0f}, .has_horizontal_bar = true});
    fixture.RunFrames(3);
    const Entity handle = fixture.GetHandle(*fixture.bar);
    const uint64_t layout_id = handle.Read<UiLayoutResult>().layout_id;
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    fixture.RunFrame();
    CHECK(SDEngine::Tests::GetThreadAllocationCount() == before);
    CHECK(handle.Read<UiLayoutResult>().layout_id == layout_id);
}

TEST_CASE("ui components: scrollbar round trip")
{
    SDEngine::Scene::Scene scene;
    const Entity bar = *scene.CreateEntity(TestGuid(1));
    const Entity second = *scene.CreateEntity(TestGuid(2));
    const Entity scroll = *scene.CreateEntity(TestGuid(3));
    for (const Entity& entity : {bar, second, scroll})
    {
        entity.Add(EntityInfo{.name = "scrollbar"});
        entity.Add(Transform{});
        entity.Add(RectTransform{});
    }
    Scrollbar expected;
    expected.enabled = false;
    expected.interactable = false;
    expected.target_graphic = {TestGuid(2)};
    expected.normal_color = {0.1f, 0.2f, 0.3f, 0.4f};
    expected.highlighted_color = {0.2f, 0.3f, 0.4f, 0.5f};
    expected.pressed_color = {0.3f, 0.4f, 0.5f, 0.6f};
    expected.disabled_color = {0.4f, 0.5f, 0.6f, 0.7f};
    expected.fade_duration = 0.5f;
    expected.handle_rect = {TestGuid(3)};
    expected.direction = SliderDirection::TopToBottom;
    expected.value = 0.25f;
    expected.size = 0.75f;
    bar.Add(expected);
    second.Add(Scrollbar{});
    scroll.Add(ScrollRect{.horizontal_scrollbar = {TestGuid(1)}, .vertical_scrollbar = {TestGuid(2)}});

    const auto text = SDEngine::Scene::WriteSceneYaml(scene);
    REQUIRE(text.has_value());
    CAPTURE(*text);
    for (const char* name :
         {"m_HandleRect:", "m_Direction:", "m_Value:", "m_Size:", "m_HorizontalScrollbar:", "m_VerticalScrollbar:"})
    {
        CAPTURE(name);
        CHECK(text->find(name) != std::string::npos);
    }

    SDEngine::Scene::Scene loaded;
    const auto result = SDEngine::Scene::LoadSceneYaml(loaded, *text);
    INFO((result.has_value() ? std::string() : result.error().message));
    REQUIRE(result.has_value());
    const Scrollbar& actual = loaded.FindEntity(TestGuid(1))->Read<Scrollbar>();
    CHECK(actual.enabled == expected.enabled);
    CHECK(actual.interactable == expected.interactable);
    CHECK(actual.target_graphic.guid == expected.target_graphic.guid);
    CHECK(actual.normal_color == expected.normal_color);
    CHECK(actual.highlighted_color == expected.highlighted_color);
    CHECK(actual.pressed_color == expected.pressed_color);
    CHECK(actual.disabled_color == expected.disabled_color);
    CHECK(actual.fade_duration == expected.fade_duration);
    CHECK(actual.handle_rect.guid == expected.handle_rect.guid);
    CHECK(actual.direction == expected.direction);
    CHECK(actual.value == expected.value);
    CHECK(actual.size == expected.size);
    const ScrollRect& actual_scroll = loaded.FindEntity(TestGuid(3))->Read<ScrollRect>();
    CHECK(actual_scroll.horizontal_scrollbar.guid == TestGuid(1));
    CHECK(actual_scroll.vertical_scrollbar.guid == TestGuid(2));
}
