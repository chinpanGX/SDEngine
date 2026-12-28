#include <cfloat>
#include <cmath>
#include <functional>
#include <initializer_list>
#include <limits>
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
#include "Scene/PlayController.h"
#include "Scene/PlayInput.h"
#include "Scene/SceneDigest.h"
#include "Scene/SceneLoader.h"
#include "Scene/SceneWriter.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"
#include "Scene/SystemTestHelpers.h"
#include "Scene/UI/SelectableState.h"
#include "Scene/UI/Slider.h"
#include "Scene/UI/SliderMath.h"
#include "Scene/UI/SliderState.h"
#include "Scene/UI/UiDrivenAnchors.h"

// Slider のドラッグ、値の整え、塗りとつまみの位置。
// 入力は InputCollector に入れ、登録されたシステムをランタイムと同じ SystemRunner で 1 フレームずつ回す。
namespace
{
    using SDEngine::FrameTiming;
    using SDEngine::Guid;
    using SDEngine::InputEvent;
    using SDEngine::InputEventType;
    using SDEngine::MouseButton;
    using SDEngine::Quaternion;
    using SDEngine::Vector2;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::EntityInfo;
    using SDEngine::Scene::PlayState;
    using SDEngine::Scene::RectTransform;
    using SDEngine::Scene::SanitizeSliderValue;
    using SDEngine::Scene::Slider;
    using SDEngine::Scene::SliderDirection;
    using SDEngine::Scene::SliderState;
    using SDEngine::Scene::SystemDesc;
    using SDEngine::Scene::UiDrivenAnchors;
    using SDEngine::Scene::UiLayoutResult;
    using SDEngine::Scene::WasChangedByUser;
    using SDEngine::Tests::TestGuid;

    constexpr float CENTER_X = 200.0f;
    constexpr float CENTER_Y = 150.0f;
    constexpr float TOLERANCE = 0.001f;
    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
    constexpr float INFINITE_VALUE = std::numeric_limits<float>::infinity();

    constexpr SliderDirection ALL_DIRECTIONS[] = {SliderDirection::LeftToRight, SliderDirection::RightToLeft,
                                                  SliderDirection::BottomToTop, SliderDirection::TopToBottom};

    bool IsNear(float value, float expected)
    {
        return std::abs(value - expected) <= TOLERANCE;
    }

    // 塗りとつまみの参照先の作り方。
    enum class Part
    {
        Normal,
        Empty,
        Unknown,
        WithoutParent,
        // 親が Rect Transform を持たないので、親に UiLayoutResult が付かない。
        ParentWithoutLayout,
    };

    constexpr Part BROKEN_PARTS[] = {Part::Empty, Part::Unknown, Part::WithoutParent, Part::ParentWithoutLayout};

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

    struct SliderOptions
    {
        Part fill = Part::Normal;
        Part handle = Part::Normal;
        SliderDirection direction = SliderDirection::LeftToRight;
        float min_value = 0.0f;
        float max_value = 10.0f;
        float value = 0.0f;
        bool whole_numbers = false;
        Quaternion rotation;
        PlayState state = PlayState::Playing;
        // 偽なら、SystemRunner に play_input を渡さず、is_playing を真にして回す。
        bool passes_input = true;
        // 真なら、UI のほかも含めて、登録された全部のシステムを回す。
        bool runs_all_systems = false;
    };

    // 画面は 400 × 300、倍率 1。Slider は中心 (200, 150)、200 × 200。左下は Canvas の (100, 50)。
    struct SliderFixture
    {
        explicit SliderFixture(const SliderOptions& options = {}) : passes_input(options.passes_input)
        {
            std::vector<SystemDesc> table;
            const auto& registry = SDEngine::Scene::SystemRegistry::Get();
            if (options.runs_all_systems)
            {
                table.assign_range(registry.GetSystems());
            }
            else
            {
                for (const char* name : {"PlayInputSystem", "UiPointerSystem", "UiSelectableSystem", "UiSliderSystem",
                                         "UiSliderVisualSystem", "UiSelectableColorSystem", "UiLayoutSystem"})
                {
                    const auto desc = registry.Find(name);
                    REQUIRE(desc.has_value());
                    table.push_back(desc->get());
                }
            }
            table.push_back(this->MakeScriptDesc("SliderScript", FrameTiming::Simulation, &this->script, {}));
            // 名前の順で UI のシステムより前に並ぶ、入力を読むシステム。UI のシステムが先に動くことを見る。
            table.push_back(this->MakeScriptDesc("AReader", FrameTiming::Initialization, &this->early_script,
                                                 {.after = {"PlayInputSystem"}}));
            const auto schedule = SDEngine::Scene::BuildSchedule(table);
            REQUIRE(schedule.has_value());
            this->runner.emplace(*schedule);
            this->controller.SetState(options.state);
            this->ui.scene.SetUiScreenSize({400, 300});
            this->canvas = this->ui.MakeCanvas();
            this->slider = this->MakeSlider(options);
            this->play_input.collector.Collect(std::initializer_list<InputEvent>{
                {.type = InputEventType::FocusGained}, {.type = InputEventType::MouseMove, .x = 10.0f, .y = 10.0f}});
        }

        static SystemDesc MakeScriptDesc(const char* name, FrameTiming timing, const std::function<void()>* script,
                                         SDEngine::Scene::SystemOptions options)
        {
            return SDEngine::Tests::MakeDesc(
                name, timing, [script]() { return std::make_unique<ScriptSystem>(script); }, std::move(options));
        }

        Entity MakeSlider(const SliderOptions& options)
        {
            Entity entity = this->ui.MakeImage(*this->canvas,
                                               {.anchor_min = {0.0f, 0.0f},
                                                .anchor_max = {0.0f, 0.0f},
                                                .anchored_position = {CENTER_X, CENTER_Y},
                                                .size_delta = {200.0f, 200.0f}},
                                               {.local_rotation = options.rotation});
            Slider component;
            component.target_graphic = {entity.GetGuid()};
            component.direction = options.direction;
            component.min_value = options.min_value;
            component.max_value = options.max_value;
            component.value = options.value;
            component.whole_numbers = options.whole_numbers;
            component.fill_rect = {this->MakePart(options.fill, entity, {0.0f, 0.0f})};
            component.handle_rect = {this->MakePart(
                options.handle, entity, IsVertical(options.direction) ? Vector2{0.0f, 20.0f} : Vector2{20.0f, 0.0f})};
            entity.Add(component);
            return entity;
        }

        Guid MakePart(Part part, Entity parent, Vector2 size_delta)
        {
            const RectTransform rect{.size_delta = size_delta};
            switch (part)
            {
            case Part::Normal:
                return this->ui.MakeImage(parent, rect).GetGuid();
            case Part::Unknown:
                return TestGuid(9999);
            case Part::WithoutParent: {
                const Entity entity = this->ui.Make();
                entity.Add(rect);
                return entity.GetGuid();
            }
            case Part::ParentWithoutLayout:
                return this->ui.MakeRect(this->ui.Make(parent), rect).GetGuid();
            case Part::Empty:
                break;
            }
            return Guid{};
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

        // 1 フレームだけ、スクリプトで Value を書く。
        void RunFrameWithValue(float value)
        {
            this->script = [this, value]() { this->GetSlider().value = value; };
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

        void Move(float x, float y = CENTER_Y)
        {
            this->play_input.collector.Collect(
                std::initializer_list<InputEvent>{{.type = InputEventType::MouseMove, .x = x, .y = y}});
            this->RunFrame();
        }

        void Release()
        {
            this->play_input.collector.Collect(
                std::initializer_list<InputEvent>{{.type = InputEventType::MouseUp, .button = MouseButton::Left}});
            this->RunFrame();
        }

        [[nodiscard]] Slider& GetSlider()
        {
            return this->slider->Get<Slider>();
        }

        [[nodiscard]] float GetValue() const
        {
            return this->slider->Read<Slider>().value;
        }

        [[nodiscard]] bool WasChanged() const
        {
            return WasChangedByUser(*this->slider);
        }

        [[nodiscard]] Entity GetFill()
        {
            return this->Find(this->slider->Read<Slider>().fill_rect.guid);
        }

        [[nodiscard]] Entity GetHandle()
        {
            return this->Find(this->slider->Read<Slider>().handle_rect.guid);
        }

        [[nodiscard]] Entity Find(const Guid& guid)
        {
            const std::optional<Entity> found = this->ui.scene.FindEntity(guid);
            REQUIRE(found.has_value());
            return *found;
        }

        [[nodiscard]] float GetFillWidth()
        {
            return this->GetFill().Read<UiLayoutResult>().rect.size.x;
        }

        static constexpr float FRAME_SECONDS = 0.125f;

        bool passes_input;
        std::function<void()> script;
        std::function<void()> early_script;
        SDEngine::TaskScheduler scheduler;
        std::optional<SDEngine::Scene::SystemRunner> runner;
        SDEngine::Tests::UiSceneFixture ui;
        SDEngine::Scene::PlayController controller;
        SDEngine::Scene::PlayInput play_input;
        std::optional<Entity> canvas;
        std::optional<Entity> slider;
    };

    // 回転の無い要素の左下（Canvas の点）。
    Vector2 GetMinPoint(Entity entity)
    {
        const UiLayoutResult& layout = entity.Read<UiLayoutResult>();
        return {layout.world._41 + layout.rect.min.x, layout.world._42 + layout.rect.min.y};
    }

    Vector2 GetCenterPoint(Entity entity)
    {
        const Vector2 min = GetMinPoint(entity);
        const Vector2 size = entity.Read<UiLayoutResult>().rect.size;
        return {min.x + size.x * 0.5f, min.y + size.y * 0.5f};
    }

    void CheckPoint(Vector2 value, Vector2 expected)
    {
        CAPTURE(value.x);
        CAPTURE(value.y);
        CHECK(IsNear(value.x, expected.x));
        CHECK(IsNear(value.y, expected.y));
    }

    void CheckSameRectTransform(const RectTransform& value, const RectTransform& expected)
    {
        CHECK(value.anchor_min == expected.anchor_min);
        CHECK(value.anchor_max == expected.anchor_max);
        CHECK(value.anchored_position == expected.anchored_position);
        CHECK(value.size_delta == expected.size_delta);
        CHECK(value.pivot == expected.pivot);
    }
}

TEST_CASE("ui slider: four directions")
{
    constexpr float EXPECTED[] = {2.5f, 7.5f, 7.0f, 3.0f};
    for (uint32_t index = 0; index < std::size(ALL_DIRECTIONS); ++index)
    {
        CAPTURE(index);
        SliderFixture fixture({.handle = Part::Empty, .direction = ALL_DIRECTIONS[index]});
        fixture.RunFrame();
        fixture.Press(150.0f, 110.0f);
        CHECK(IsNear(fixture.GetValue(), EXPECTED[index]));
        CHECK(fixture.WasChanged());
    }
}

TEST_CASE("ui slider: rotated slider")
{
    // Z に 90 度。
    SliderFixture fixture({.handle = Part::Empty, .rotation = {0.0f, 0.0f, 0.70710678f, 0.70710678f}});
    fixture.RunFrame();
    fixture.Press(200.0f, 200.0f);
    CHECK(IsNear(fixture.GetValue(), 2.5f));
}

TEST_CASE("ui slider: min above zero")
{
    SliderFixture fixture({.handle = Part::Empty, .min_value = -10.0f, .max_value = 30.0f, .value = 30.0f});
    fixture.RunFrame();
    fixture.Press(150.0f, 110.0f);
    CHECK(IsNear(fixture.GetValue(), 0.0f));
}

TEST_CASE("ui slider: drag stops at the ends")
{
    SliderFixture fixture;
    fixture.RunFrame();
    fixture.Press(100.0f);
    CHECK_FALSE(fixture.WasChanged());
    fixture.Move(900.0f);
    CHECK(fixture.GetValue() == 10.0f);
    CHECK(fixture.WasChanged());
    fixture.Move(950.0f);
    CHECK(fixture.GetValue() == 10.0f);
    CHECK_FALSE(fixture.WasChanged());
    fixture.Move(-500.0f);
    CHECK(fixture.GetValue() == 0.0f);
    CHECK(fixture.WasChanged());
    fixture.Move(-550.0f);
    CHECK(fixture.GetValue() == 0.0f);
    CHECK_FALSE(fixture.WasChanged());
}

TEST_CASE("ui slider: handle keeps the grab point")
{
    SliderFixture fixture({.value = 5.0f});
    fixture.RunFrame();
    fixture.Press(205.0f);
    CHECK(fixture.GetValue() == 5.0f);
    CHECK_FALSE(fixture.WasChanged());
    fixture.Move(225.0f);
    CHECK(IsNear(fixture.GetValue(), 6.0f));
    CHECK(fixture.WasChanged());
}

TEST_CASE("ui slider: child of the handle keeps the grab point")
{
    SliderFixture fixture({.value = 5.0f});
    fixture.ui.MakeImage(fixture.GetHandle(), {.size_delta = {20.0f, 20.0f}});
    fixture.RunFrame();
    fixture.Press(205.0f);
    CHECK(fixture.GetValue() == 5.0f);
    fixture.Move(225.0f);
    CHECK(IsNear(fixture.GetValue(), 6.0f));
}

TEST_CASE("ui slider: holding still keeps the value")
{
    SliderFixture fixture({.max_value = 3.0f, .value = 0.8f});
    fixture.RunFrame();
    fixture.Press(155.0f);
    for (uint32_t frame = 0; frame < 4; ++frame)
    {
        CAPTURE(frame);
        CHECK(fixture.GetValue() == 0.8f);
        CHECK_FALSE(fixture.WasChanged());
        if (frame < 3)
        {
            fixture.RunFrame();
        }
    }
    fixture.RunFrameWithValue(1.2f);
    CHECK(fixture.GetValue() == 1.2f);
    CHECK_FALSE(fixture.WasChanged());
    fixture.RunFrame();
    CHECK(fixture.GetValue() == 1.2f);
    CHECK_FALSE(fixture.WasChanged());
    fixture.Move(175.0f);
    CHECK(IsNear(fixture.GetValue(), 1.1f));
    CHECK(fixture.WasChanged());
}

TEST_CASE("ui slider: bar click jumps")
{
    SliderFixture fixture;
    fixture.RunFrame();
    fixture.Press(250.0f);
    CHECK(IsNear(fixture.GetValue(), 7.5f));
    CHECK(fixture.WasChanged());
}

TEST_CASE("ui slider: click inside one frame")
{
    SliderFixture fixture;
    fixture.RunFrame();
    fixture.play_input.collector.Collect(
        std::initializer_list<InputEvent>{{.type = InputEventType::MouseMove, .x = 250.0f, .y = CENTER_Y},
                                          {.type = InputEventType::MouseDown, .button = MouseButton::Left},
                                          {.type = InputEventType::MouseUp, .button = MouseButton::Left}});
    fixture.RunFrame();
    CHECK(IsNear(fixture.GetValue(), 7.5f));
    CHECK(fixture.WasChanged());
}

TEST_CASE("ui slider: whole numbers")
{
    for (const auto& [x, expected] : {std::pair{148.0f, 2.0f}, std::pair{152.0f, 3.0f}})
    {
        CAPTURE(x);
        SliderFixture fixture({.whole_numbers = true});
        fixture.RunFrame();
        fixture.Press(x);
        CHECK(fixture.GetValue() == expected);
    }
}

TEST_CASE("ui slider: whole numbers from a script")
{
    SliderFixture fixture({.whole_numbers = true});
    fixture.RunFrame();
    fixture.RunFrameWithValue(2.6f);
    CHECK(fixture.GetValue() == 3.0f);
    fixture.RunFrameWithValue(12.4f);
    CHECK(fixture.GetValue() == 10.0f);
    CHECK_FALSE(fixture.WasChanged());
}

TEST_CASE("ui slider: script write moves the parts")
{
    SliderFixture fixture;
    fixture.RunFrame();
    fixture.RunFrameWithValue(2.5f);
    CHECK(IsNear(fixture.GetFillWidth(), 50.0f));
    CHECK(IsNear(GetCenterPoint(fixture.GetHandle()).x, 150.0f));
    CHECK_FALSE(fixture.WasChanged());
    fixture.RunFrame();
    CHECK_FALSE(fixture.WasChanged());
}

TEST_CASE("ui slider: parts of the four directions")
{
    struct Expected
    {
        Vector2 fill_min;
        Vector2 fill_size;
        Vector2 handle_center;
    };
    constexpr Expected EXPECTED[] = {
        {{100.0f, 50.0f}, {50.0f, 200.0f}, {150.0f, 150.0f}},
        {{250.0f, 50.0f}, {50.0f, 200.0f}, {250.0f, 150.0f}},
        {{100.0f, 50.0f}, {200.0f, 50.0f}, {200.0f, 100.0f}},
        {{100.0f, 200.0f}, {200.0f, 50.0f}, {200.0f, 200.0f}},
    };
    for (uint32_t index = 0; index < std::size(ALL_DIRECTIONS); ++index)
    {
        CAPTURE(index);
        SliderFixture fixture({.direction = ALL_DIRECTIONS[index], .value = 2.5f});
        fixture.RunFrame();
        CheckPoint(GetMinPoint(fixture.GetFill()), EXPECTED[index].fill_min);
        CheckPoint(fixture.GetFill().Read<UiLayoutResult>().rect.size, EXPECTED[index].fill_size);
        CheckPoint(GetCenterPoint(fixture.GetHandle()), EXPECTED[index].handle_center);
    }
}

TEST_CASE("ui slider: shared part uses the handle anchors")
{
    SliderFixture fixture({.handle = Part::Empty, .value = 2.5f});
    fixture.GetSlider().handle_rect = fixture.GetSlider().fill_rect;
    for (uint32_t frame = 0; frame < 2; ++frame)
    {
        CAPTURE(frame);
        fixture.RunFrame();
        CHECK(IsNear(fixture.GetFillWidth(), 0.0f));
        CHECK(IsNear(GetCenterPoint(fixture.GetFill()).x, 150.0f));
    }
}

TEST_CASE("ui slider: rect transform is unchanged")
{
    for (const SliderDirection direction : ALL_DIRECTIONS)
    {
        SliderFixture fixture({.direction = direction, .value = 2.5f});
        const RectTransform fill = fixture.GetFill().Read<RectTransform>();
        const RectTransform handle = fixture.GetHandle().Read<RectTransform>();
        const auto digest = SDEngine::Scene::ComputeSceneDigest(fixture.ui.scene);
        fixture.RunFrames(2);
        REQUIRE(fixture.GetFill().Has<UiDrivenAnchors>());
        CheckSameRectTransform(fixture.GetFill().Read<RectTransform>(), fill);
        CheckSameRectTransform(fixture.GetHandle().Read<RectTransform>(), handle);
        CHECK(SDEngine::Scene::ComputeSceneDigest(fixture.ui.scene) == digest);
    }
}

TEST_CASE("ui slider: equal min and max")
{
    SliderFixture fixture({.min_value = 3.0f, .max_value = 3.0f, .value = 3.0f});
    const auto check = [&]() {
        CHECK(fixture.GetValue() == 3.0f);
        CHECK(GetSliderRatio(fixture.GetSlider()) == 0.0f);
        CHECK(fixture.GetFillWidth() == 0.0f);
        CHECK(IsNear(GetCenterPoint(fixture.GetHandle()).x, 100.0f));
        CHECK_FALSE(fixture.WasChanged());
    };
    fixture.RunFrame();
    check();
    fixture.Press(250.0f);
    check();
    fixture.Move(150.0f);
    check();
}

TEST_CASE("ui slider: reversed range")
{
    SliderFixture fixture({.handle = Part::Empty, .min_value = 10.0f, .max_value = 0.0f});
    fixture.RunFrame();
    fixture.Press(150.0f);
    CHECK(IsNear(fixture.GetValue(), 7.5f));
    fixture.RunFrameWithValue(12.0f);
    CHECK(fixture.GetValue() == 10.0f);
}

TEST_CASE("ui slider: invalid range")
{
    for (const auto& [min_value, max_value] :
         {std::pair{NOT_A_NUMBER, 10.0f}, std::pair{0.0f, NOT_A_NUMBER}, std::pair{-INFINITE_VALUE, 10.0f},
          std::pair{0.0f, INFINITE_VALUE}, std::pair{-FLT_MAX, FLT_MAX}})
    {
        CAPTURE(min_value);
        CAPTURE(max_value);
        SliderFixture fixture({.min_value = min_value, .max_value = max_value, .value = 2.5f});
        const auto check = [&]() {
            CHECK(fixture.GetValue() == 2.5f);
            CHECK_FALSE(fixture.WasChanged());
            CHECK(fixture.GetFillWidth() == 0.0f);
        };
        fixture.RunFrame();
        check();
        fixture.Press(250.0f);
        check();
        fixture.Move(200.0f);
        check();
    }
    Slider slider;
    slider.min_value = NOT_A_NUMBER;
    CHECK(SanitizeSliderValue(slider, 12.0f) == 12.0f);
}

TEST_CASE("ui slider: invalid value recovers by the user")
{
    for (const float value : {NOT_A_NUMBER, INFINITE_VALUE})
    {
        CAPTURE(value);
        const auto is_original = [value](float read) { return std::isnan(value) ? std::isnan(read) : read == value; };
        const auto check_unchanged = [&](SliderFixture& fixture) {
            CHECK(is_original(fixture.GetValue()));
            CHECK(fixture.GetFillWidth() == 0.0f);
            CHECK_FALSE(fixture.WasChanged());
        };
        {
            SliderFixture fixture({.value = value});
            fixture.RunFrame();
            check_unchanged(fixture);
            fixture.Press(250.0f);
            CHECK(IsNear(fixture.GetValue(), 7.5f));
            CHECK(fixture.WasChanged());
        }
        {
            SliderFixture fixture({.value = value});
            fixture.RunFrame();
            fixture.Press(100.0f);
            check_unchanged(fixture);
            fixture.Move(120.0f);
            CHECK(IsNear(fixture.GetValue(), 1.0f));
            CHECK(fixture.WasChanged());
        }
        CHECK(is_original(SanitizeSliderValue(Slider{}, value)));
    }
}

TEST_CASE("ui slider: missing handle uses the fill parent")
{
    for (const Part part : BROKEN_PARTS)
    {
        CAPTURE(static_cast<int>(part));
        SliderFixture fixture({.handle = part});
        fixture.RunFrame();
        fixture.Press(250.0f);
        CHECK(IsNear(fixture.GetValue(), 7.5f));
        CHECK(fixture.WasChanged());
    }
}

TEST_CASE("ui slider: missing fill uses the handle parent")
{
    for (const Part part : BROKEN_PARTS)
    {
        CAPTURE(static_cast<int>(part));
        SliderFixture fixture({.fill = part});
        fixture.RunFrame();
        fixture.Press(250.0f);
        CHECK(IsNear(fixture.GetValue(), 7.5f));
        CHECK(fixture.WasChanged());
    }
}

TEST_CASE("ui slider: no usable part")
{
    for (const Part part : BROKEN_PARTS)
    {
        CAPTURE(static_cast<int>(part));
        SliderFixture fixture({.fill = part, .handle = part});
        fixture.RunFrame();
        fixture.Press(250.0f);
        REQUIRE(fixture.play_input.ui_pointer.active_selectable == fixture.slider->GetGuid());
        CHECK(fixture.GetValue() == 0.0f);
        CHECK_FALSE(fixture.WasChanged());
        fixture.Move(150.0f);
        CHECK(fixture.GetValue() == 0.0f);
        CHECK_FALSE(fixture.WasChanged());
    }
}

TEST_CASE("ui slider: zero sized area")
{
    SliderFixture fixture({.handle = Part::Empty});
    const Entity area = fixture.ui.MakeRect(*fixture.slider, {.size_delta = {0.0f, 200.0f}});
    fixture.GetSlider().handle_rect = {fixture.MakePart(Part::Normal, area, {20.0f, 0.0f})};
    fixture.RunFrame();
    fixture.Press(250.0f);
    REQUIRE(fixture.play_input.ui_pointer.active_selectable == fixture.slider->GetGuid());
    CHECK(fixture.GetValue() == 0.0f);
    CHECK_FALSE(fixture.WasChanged());
}

TEST_CASE("ui slider: press without a ratio resets the grab")
{
    SliderFixture fixture({.handle = Part::Empty, .value = 5.0f});
    const Entity area = fixture.ui.MakeRect(*fixture.slider, {.size_delta = {200.0f, 200.0f}});
    fixture.GetSlider().handle_rect = {fixture.MakePart(Part::Normal, area, {20.0f, 0.0f})};
    fixture.RunFrame();
    fixture.Press(205.0f);
    REQUIRE(IsNear(fixture.slider->Read<SliderState>().grab_offset, 0.025f));
    fixture.Release();
    area.Get<RectTransform>().size_delta.x = 0.0f;
    fixture.RunFrame();
    fixture.Press(250.0f);
    CHECK(fixture.GetValue() == 5.0f);
    CHECK_FALSE(fixture.WasChanged());
    area.Get<RectTransform>().size_delta.x = 200.0f;
    // 操作は、前のフレームの配置を使う。
    fixture.RunFrames(2);
    CHECK(IsNear(fixture.GetValue(), 7.5f));
    CHECK(fixture.WasChanged());
}

TEST_CASE("ui slider: not interactable")
{
    {
        SliderFixture fixture;
        fixture.GetSlider().interactable = false;
        fixture.RunFrame();
        fixture.Press(250.0f);
        CHECK(fixture.GetValue() == 0.0f);
        CHECK_FALSE(fixture.WasChanged());
    }
    SliderFixture fixture;
    fixture.RunFrame();
    fixture.Press(250.0f);
    REQUIRE(IsNear(fixture.GetValue(), 7.5f));
    fixture.GetSlider().interactable = false;
    fixture.Move(150.0f);
    CHECK(IsNear(fixture.GetValue(), 7.5f));
    CHECK_FALSE(fixture.WasChanged());
}

TEST_CASE("ui slider: stopped scene shows the value")
{
    for (const auto& [value, width] : {std::pair{2.5f, 50.0f}, std::pair{12.0f, 200.0f}})
    {
        CAPTURE(value);
        SliderFixture fixture({.value = value, .state = PlayState::Stopped});
        fixture.RunFrame();
        CHECK(IsNear(fixture.GetFillWidth(), width));
        CHECK(fixture.GetValue() == value);
    }
}

TEST_CASE("ui slider: no play input keeps the value")
{
    SliderFixture fixture({.value = 12.0f, .passes_input = false});
    fixture.RunFrame();
    CHECK(IsNear(fixture.GetFillWidth(), 200.0f));
    CHECK(fixture.GetValue() == 12.0f);
}

TEST_CASE("ui slider: paused scene keeps the value")
{
    SliderFixture fixture;
    fixture.RunFrame();
    fixture.controller.SetState(PlayState::Paused);
    fixture.GetSlider().value = 12.0f;
    fixture.RunFrame();
    CHECK(IsNear(fixture.GetFillWidth(), 200.0f));
    CHECK(fixture.GetValue() == 12.0f);
    fixture.controller.RequestStep();
    fixture.RunFrame();
    REQUIRE(fixture.controller.GetState() == PlayState::Paused);
    CHECK(fixture.GetValue() == 10.0f);
}

TEST_CASE("ui slider: disabled slider keeps its parts")
{
    for (const bool is_inactive : {false, true})
    {
        CAPTURE(is_inactive);
        SliderFixture fixture({.value = 2.5f});
        fixture.RunFrame();
        const auto check = [&](float width, float value) {
            CHECK(IsNear(fixture.GetFillWidth(), width));
            CHECK(fixture.GetValue() == value);
            CHECK(fixture.GetFill().Has<UiDrivenAnchors>());
            CHECK(fixture.GetHandle().Has<UiDrivenAnchors>());
        };
        if (is_inactive)
        {
            fixture.slider->Get<EntityInfo>().is_active = false;
        }
        else
        {
            fixture.GetSlider().enabled = false;
        }
        fixture.RunFrame();
        check(50.0f, 2.5f);
        fixture.Press(250.0f);
        fixture.Release();
        check(50.0f, 2.5f);
        fixture.GetSlider().value = 12.0f;
        fixture.RunFrame();
        check(200.0f, 10.0f);
    }
}

TEST_CASE("ui slider: driven anchors override the layout")
{
    SDEngine::Tests::UiSceneFixture ui;
    const Entity parent = ui.MakeRect(ui.MakeCanvas(), {.size_delta = {200.0f, 200.0f}});
    const Entity child = ui.MakeRect(parent, {.size_delta = {0.0f, 0.0f}});
    const RectTransform original = child.Read<RectTransform>();
    uint64_t previous_id = 0;
    const auto check = [&](Vector2 size, bool is_changed) {
        ui.Update();
        const UiLayoutResult& layout = child.Read<UiLayoutResult>();
        CheckPoint(layout.rect.size, size);
        CHECK((layout.layout_id != previous_id) == is_changed);
        previous_id = layout.layout_id;
        CheckSameRectTransform(child.Read<RectTransform>(), original);
    };
    check({0.0f, 0.0f}, true);
    child.Add(UiDrivenAnchors{.anchor_min = {0.0f, 0.0f}, .anchor_max = {0.25f, 1.0f}});
    check({50.0f, 200.0f}, true);
    CheckPoint(GetMinPoint(child), GetMinPoint(parent));
    check({50.0f, 200.0f}, false);
    child.Remove<UiDrivenAnchors>();
    check({0.0f, 0.0f}, true);
}

TEST_CASE("ui slider: state follows the slider")
{
    SliderFixture fixture({.passes_input = false});
    const Entity second = fixture.MakeSlider({});
    second.Get<Slider>().enabled = false;
    fixture.RunFrame();
    CHECK(fixture.slider->Has<SliderState>());
    CHECK(second.Has<SliderState>());
    fixture.slider->Remove<Slider>();
    fixture.RunFrame();
    CHECK_FALSE(fixture.slider->Has<SliderState>());
    CHECK(second.Has<SliderState>());
}

TEST_CASE("ui slider: scripts read the value in the same frame")
{
    SliderFixture fixture({.runs_all_systems = true});
    fixture.RunFrame();
    float read_value = 0.0f;
    bool read_changed = false;
    fixture.early_script = [&]() {
        read_value = fixture.GetValue();
        read_changed = fixture.WasChanged();
    };
    fixture.Press(250.0f);
    CHECK(IsNear(read_value, 7.5f));
    CHECK(read_changed);
}

TEST_CASE("ui slider: driven anchors are removed")
{
    enum class Change
    {
        ClearFill,
        ReplaceFill,
        RemoveSlider,
    };
    for (const Change change : {Change::ClearFill, Change::ReplaceFill, Change::RemoveSlider})
    {
        CAPTURE(static_cast<int>(change));
        SliderFixture fixture({.value = 2.5f});
        fixture.RunFrame();
        const Entity fill = fixture.GetFill();
        const Entity handle = fixture.GetHandle();
        REQUIRE(fill.Has<UiDrivenAnchors>());
        REQUIRE(handle.Has<UiDrivenAnchors>());
        using SDEngine::Scene::UiDrivenFlags;
        CHECK(fill.Read<UiLayoutResult>().driven == UiDrivenFlags::Anchors);
        CHECK(handle.Read<UiLayoutResult>().driven == UiDrivenFlags::Anchors);
        std::optional<Entity> replacement;
        switch (change)
        {
        case Change::ClearFill:
            fixture.GetSlider().fill_rect = {};
            break;
        case Change::ReplaceFill:
            replacement = fixture.ui.MakeRect(*fixture.slider, fill.Read<RectTransform>());
            fixture.GetSlider().fill_rect = {replacement->GetGuid()};
            break;
        case Change::RemoveSlider:
            fixture.slider->Remove<Slider>();
            break;
        }
        fixture.RunFrames(2);
        CHECK_FALSE(fill.Has<UiDrivenAnchors>());
        CheckPoint(fill.Read<UiLayoutResult>().rect.size, {0.0f, 0.0f});
        CHECK(handle.Has<UiDrivenAnchors>() == (change != Change::RemoveSlider));
        CHECK(fill.Read<UiLayoutResult>().driven == UiDrivenFlags::None);
        CHECK(handle.Read<UiLayoutResult>().driven ==
              (change != Change::RemoveSlider ? UiDrivenFlags::Anchors : UiDrivenFlags::None));
        if (replacement)
        {
            CHECK(replacement->Read<UiLayoutResult>().driven == UiDrivenFlags::Anchors);
            CHECK(IsNear(replacement->Read<UiLayoutResult>().rect.size.x, 50.0f));
        }
    }
}

TEST_CASE("ui slider: steady frame does not allocate")
{
    for (const bool is_held : {false, true})
    {
        CAPTURE(is_held);
        SliderFixture fixture;
        fixture.RunFrame();
        if (is_held)
        {
            fixture.Press(250.0f);
        }
        fixture.RunFrames(3);
        REQUIRE(fixture.GetFill().Has<UiDrivenAnchors>());
        const uint64_t layout_id = fixture.GetFill().Read<UiLayoutResult>().layout_id;
        const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
        fixture.RunFrame();
        CHECK(SDEngine::Tests::GetThreadAllocationCount() == before);
        CHECK(fixture.GetFill().Read<UiLayoutResult>().layout_id == layout_id);
    }
}

TEST_CASE("ui slider: fields round trip")
{
    SDEngine::Scene::Scene scene;
    const Guid guid = TestGuid(1);
    Entity entity = *scene.CreateEntity(guid);
    entity.Add(EntityInfo{.name = "slider"});
    entity.Add(SDEngine::Scene::Transform{});
    entity.Add(RectTransform{});
    Slider slider;
    slider.enabled = false;
    slider.interactable = false;
    slider.target_graphic = {guid};
    slider.normal_color = {0.125f, 0.25f, 0.375f, 0.5f};
    slider.highlighted_color = {0.25f, 0.375f, 0.5f, 0.625f};
    slider.pressed_color = {0.375f, 0.5f, 0.625f, 0.75f};
    slider.disabled_color = {0.5f, 0.625f, 0.75f, 0.875f};
    slider.fade_duration = 0.25f;
    slider.fill_rect = {guid};
    slider.handle_rect = {guid};
    slider.direction = SliderDirection::TopToBottom;
    slider.min_value = -2.5f;
    slider.max_value = 7.5f;
    slider.whole_numbers = true;
    slider.value = 3.25f;
    entity.Add(slider);

    const auto text = SDEngine::Scene::WriteSceneYaml(scene);
    REQUIRE(text.has_value());
    CAPTURE(*text);
    for (const char* name : {"--- !u!114 ", "m_TypeName: \"Slider\"", "m_FillRect:", "m_HandleRect:", "m_Direction: 3",
                             "m_MinValue:", "m_MaxValue:", "m_WholeNumbers:", "m_Value:"})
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
    REQUIRE(loaded_entity->Has<Slider>());
    const Slider& read = loaded_entity->Read<Slider>();
    CHECK(read.enabled == slider.enabled);
    CHECK(read.interactable == slider.interactable);
    CHECK(read.target_graphic == slider.target_graphic);
    CHECK(read.normal_color == slider.normal_color);
    CHECK(read.highlighted_color == slider.highlighted_color);
    CHECK(read.pressed_color == slider.pressed_color);
    CHECK(read.disabled_color == slider.disabled_color);
    CHECK(read.fade_duration == slider.fade_duration);
    CHECK(read.fill_rect == slider.fill_rect);
    CHECK(read.handle_rect == slider.handle_rect);
    CHECK(read.direction == slider.direction);
    CHECK(read.min_value == slider.min_value);
    CHECK(read.max_value == slider.max_value);
    CHECK(read.whole_numbers == slider.whole_numbers);
    CHECK(read.value == slider.value);
}
