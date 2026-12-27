#include <array>
#include <cmath>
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
#include "Scene/ComponentRegistry.h"
#include "Scene/Input.h"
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
#include "Scene/UI/SelectableState.h"
#include "Scene/UI/Text.h"
#include "Scene/UI/UiGraphicTint.h"

// Button の押す判定と、状態の色。
// 入力は InputCollector に入れ、登録されたシステムをランタイムと同じ SystemRunner で 1 フレームずつ回す。
namespace
{
    using SDEngine::Color;
    using SDEngine::FrameTiming;
    using SDEngine::Guid;
    using SDEngine::InputEvent;
    using SDEngine::InputEventType;
    using SDEngine::MouseButton;
    using SDEngine::Scene::Button;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::EntityInfo;
    using SDEngine::Scene::Image;
    using SDEngine::Scene::Input;
    using SDEngine::Scene::PlayInput;
    using SDEngine::Scene::PlayState;
    using SDEngine::Scene::RectTransform;
    using SDEngine::Scene::SelectableState;
    using SDEngine::Scene::SelectableVisualState;
    using SDEngine::Scene::SystemDesc;
    using SDEngine::Scene::UiGraphicTint;
    using SDEngine::Scene::UiLayoutResult;
    using SDEngine::Scene::UiScreenSize;
    using SDEngine::Scene::WasChangedByUser;
    using SDEngine::Scene::WasClicked;
    using SDEngine::Tests::TestGuid;

    constexpr int32_t LEFT = 0x01;
    constexpr float FADE_TOLERANCE = 0.001f;
    // 色のテストの 1 フレームの時間。Fade Duration 0.1 秒の 4 分の 1。
    constexpr float FADE_FRAME_SECONDS = 0.025f;

    InputEvent FocusEvent(bool focused)
    {
        return {.type = focused ? InputEventType::FocusGained : InputEventType::FocusLost};
    }

    InputEvent MouseDown(MouseButton button = MouseButton::Left)
    {
        return {.type = InputEventType::MouseDown, .button = button};
    }

    InputEvent MouseUp(MouseButton button = MouseButton::Left)
    {
        return {.type = InputEventType::MouseUp, .button = button};
    }

    InputEvent MoveTo(float x, float y)
    {
        return {.type = InputEventType::MouseMove, .x = x, .y = y};
    }

    // Button の中。
    InputEvent MoveInside()
    {
        return MoveTo(200.0f, 150.0f);
    }

    // Button の外。
    InputEvent MoveOutside()
    {
        return MoveTo(10.0f, 10.0f);
    }

    // アンカーは左下。center は Anchored Position。
    RectTransform Rect(float center_x, float center_y, float width, float height)
    {
        return {.anchor_min = {0.0f, 0.0f},
                .anchor_max = {0.0f, 0.0f},
                .anchored_position = {center_x, center_y},
                .size_delta = {width, height}};
    }

    // Normal が白、Highlighted が透明な黒。補間の途中の値が、R とアルファで読める。
    Button FadeButton(float fade_duration = 0.1f)
    {
        Button button;
        button.normal_color = {1.0f, 1.0f, 1.0f, 1.0f};
        button.highlighted_color = {0.0f, 0.0f, 0.0f, 0.0f};
        button.fade_duration = fade_duration;
        return button;
    }

    struct ButtonOptions
    {
        float frame_seconds = 0.125f;
        Button button;
        // 偽なら、SystemRunner に play_input を渡さず、is_playing を真にして回す。
        bool passes_input = true;
        PlayState state = PlayState::Playing;
        // 登録されたシステムに足す、試験用のシステム。
        std::vector<SystemDesc> extra_systems;
    };

    // 画面は 400 × 300、倍率 1。Canvas と、中央の 100 × 100 の Button を置く。Target Graphic は自分の Image。
    // フォーカスを持ち、マウスを Button の外に置いて、1 フレーム回したところから始める。
    struct ButtonFixture
    {
        explicit ButtonFixture(ButtonOptions options = {})
            : frame_seconds(options.frame_seconds), passes_input(options.passes_input)
        {
            std::vector<SystemDesc> table;
            for (const char* name : {"PlayInputSystem", "UiPointerSystem", "UiSelectableSystem",
                                     "UiSelectableColorSystem", "UiLayoutSystem"})
            {
                const auto desc = SDEngine::Scene::SystemRegistry::Get().Find(name);
                REQUIRE(desc.has_value());
                table.push_back(desc->get());
            }
            for (SystemDesc& desc : options.extra_systems)
            {
                table.push_back(std::move(desc));
            }
            const auto schedule = SDEngine::Scene::BuildSchedule(table);
            REQUIRE(schedule.has_value());
            this->runner.emplace(*schedule);
            this->controller.SetState(options.state);
            this->ui.scene.SetUiScreenSize(UiScreenSize{400, 300});
            this->canvas = this->ui.MakeCanvas();
            this->button = this->MakeButton(*this->canvas, options.button);
            this->RunFrame({FocusEvent(true), MoveOutside()});
            REQUIRE(this->button->Has<UiLayoutResult>());
        }

        Entity MakeButton(Entity parent, Button settings)
        {
            Entity entity = this->ui.MakeRect(parent, Rect(200.0f, 150.0f, 100.0f, 100.0f));
            entity.Add(Image{});
            settings.target_graphic = {entity.GetGuid()};
            entity.Add(settings);
            return entity;
        }

        void RunFrame()
        {
            this->RunFrameOn(this->ui.scene);
        }

        void Inject(std::initializer_list<InputEvent> events)
        {
            this->play_input.collector.Collect(events);
        }

        void RunFrame(std::initializer_list<InputEvent> events)
        {
            this->Inject(events);
            this->RunFrame();
        }

        // 別のシーンに替えて回すときに使う。
        void RunFrameOn(SDEngine::Scene::Scene& scene)
        {
            this->scheduler.BeginFrame();
            if (!this->passes_input)
            {
                this->runner->Run(scene, SDEngine::Scene::FrameAdvance{.run_play_only = true}, this->frame_seconds);
                return;
            }
            this->play_input.play_state = this->controller.GetState();
            this->runner->Run(scene, this->controller.BeginFrame(), this->frame_seconds, &this->play_input);
        }

        // 中で押して、中で離す。
        void ClickInside()
        {
            this->RunFrame({MoveInside(), MouseDown()});
            this->RunFrame({MouseUp()});
        }

        [[nodiscard]] bool IsClicked() const
        {
            return WasClicked(*this->button);
        }

        // Target Graphic（Button の Image）に掛かっている色。
        [[nodiscard]] Color GetTint() const
        {
            REQUIRE(this->button->Has<UiGraphicTint>());
            return this->button->Read<UiGraphicTint>().color;
        }

        [[nodiscard]] SelectableVisualState GetVisualState() const
        {
            REQUIRE(this->button->Has<SelectableState>());
            return this->button->Read<SelectableState>().visual_state;
        }

        // スクリプトから、左ボタンが見えるか。
        [[nodiscard]] bool IsLeftVisible() const
        {
            const Input input(&this->play_input);
            return this->play_input.down.Test(LEFT) || this->play_input.pressed.Test(LEFT) ||
                   this->play_input.released.Test(LEFT) || input.GetMouseButton(0) || input.GetMouseButtonDown(0) ||
                   input.GetMouseButtonUp(0);
        }

        float frame_seconds;
        bool passes_input;
        SDEngine::TaskScheduler scheduler;
        std::optional<SDEngine::Scene::SystemRunner> runner;
        SDEngine::Tests::UiSceneFixture ui;
        SDEngine::Scene::PlayController controller;
        PlayInput play_input;
        std::optional<Entity> canvas;
        std::optional<Entity> button;
    };

    // R とアルファが、どちらも expected か。
    void CheckFade(const Color& actual, float expected)
    {
        CAPTURE(actual.r);
        CAPTURE(actual.a);
        CAPTURE(expected);
        CHECK(std::abs(actual.r - expected) <= FADE_TOLERANCE);
        CHECK(std::abs(actual.a - expected) <= FADE_TOLERANCE);
    }

    // マウスを外から中へ入れて 2 フレーム回す。色は 0.75、0.5 と進む。
    void FadeToHalf(ButtonFixture& fixture)
    {
        fixture.RunFrame({MoveInside()});
        CheckFade(fixture.GetTint(), 0.75f);
        fixture.RunFrame();
        CheckFade(fixture.GetTint(), 0.5f);
    }

    // 押された Button を数える、スクリプトの代わりのシステム。
    class ClickCounter final : public SDEngine::Scene::ISystem
    {
      public:
        explicit ClickCounter(int* count) : count(count)
        {
        }

        void Update(SDEngine::Scene::SystemContext& context) override
        {
            context.scene.ForEach<Button>([this](Entity entity) {
                if (WasClicked(entity))
                {
                    ++*this->count;
                }
            });
        }

      private:
        int* count;
    };

    SystemDesc MakeCounter(const char* name, FrameTiming timing, int* count, SDEngine::Scene::SystemOptions options)
    {
        return SDEngine::Tests::MakeDesc(
            name, timing, [count]() { return std::make_unique<ClickCounter>(count); }, std::move(options));
    }
}

TEST_CASE("ui button: click is true for one frame")
{
    ButtonFixture fixture;
    fixture.RunFrame({MoveInside(), MouseDown()});
    CHECK_FALSE(fixture.IsClicked());
    CHECK(fixture.GetVisualState() == SelectableVisualState::Pressed);
    fixture.RunFrame({MouseUp()});
    CHECK(fixture.IsClicked());
    fixture.RunFrame();
    CHECK_FALSE(fixture.IsClicked());
    CHECK(fixture.GetVisualState() == SelectableVisualState::Highlighted);
}

TEST_CASE("ui button: release outside is not a click")
{
    ButtonFixture fixture;
    fixture.RunFrame({MoveInside(), MouseDown()});
    CHECK_FALSE(fixture.IsClicked());
    fixture.RunFrame({MoveOutside()});
    // 外へ出ても、離すまで Pressed のまま。
    CHECK(fixture.GetVisualState() == SelectableVisualState::Pressed);
    fixture.RunFrame({MouseUp()});
    CHECK_FALSE(fixture.IsClicked());
    fixture.RunFrame();
    CHECK_FALSE(fixture.IsClicked());
    CHECK(fixture.GetVisualState() == SelectableVisualState::Normal);
}

TEST_CASE("ui button: press outside is not a click")
{
    ButtonFixture fixture;
    fixture.RunFrame({MoveOutside(), MouseDown()});
    CHECK_FALSE(fixture.IsClicked());
    fixture.RunFrame({MoveInside()});
    CHECK(fixture.GetVisualState() == SelectableVisualState::Highlighted);
    fixture.RunFrame({MouseUp()});
    CHECK_FALSE(fixture.IsClicked());
    fixture.RunFrame();
    CHECK_FALSE(fixture.IsClicked());
}

TEST_CASE("ui button: press and release in one frame")
{
    ButtonFixture fixture;
    fixture.RunFrame({MoveInside(), MouseDown(), MouseUp()});
    CHECK(fixture.IsClicked());
    fixture.RunFrame();
    CHECK_FALSE(fixture.IsClicked());
}

TEST_CASE("ui button: child text forwards to the button")
{
    ButtonFixture fixture;
    // Button と同じ四角の Text。当たるのは、手前の Text。
    Entity label = fixture.ui.MakeRect(*fixture.button, Rect(50.0f, 50.0f, 100.0f, 100.0f));
    label.Add(SDEngine::Scene::Text{.text = "A"});
    fixture.RunFrame();
    fixture.RunFrame({MoveInside(), MouseDown()});
    REQUIRE(fixture.play_input.ui_pointer.hit == label.GetGuid());
    CHECK(fixture.GetVisualState() == SelectableVisualState::Pressed);
    fixture.RunFrame({MouseUp()});
    CHECK(fixture.IsClicked());
    CHECK_FALSE(WasClicked(label));
}

TEST_CASE("ui button: right button does not click")
{
    ButtonFixture fixture;
    fixture.RunFrame({MoveInside(), MouseDown(MouseButton::Right)});
    CHECK_FALSE(fixture.IsClicked());
    CHECK(fixture.GetVisualState() == SelectableVisualState::Highlighted);
    fixture.RunFrame({MouseUp(MouseButton::Right)});
    CHECK_FALSE(fixture.IsClicked());
}

TEST_CASE("ui button: not interactable")
{
    Button settings;
    settings.interactable = false;
    ButtonFixture fixture({.button = settings});
    fixture.RunFrame({MoveInside(), MouseDown()});
    CHECK_FALSE(fixture.IsClicked());
    CHECK_FALSE(fixture.IsLeftVisible());
    CHECK(fixture.GetVisualState() == SelectableVisualState::Disabled);
    CHECK(fixture.GetTint() == settings.disabled_color);
    fixture.RunFrame({MouseUp()});
    CHECK_FALSE(fixture.IsClicked());
    CHECK_FALSE(fixture.IsLeftVisible());
    CHECK(fixture.GetTint() == settings.disabled_color);
}

TEST_CASE("ui button: disabled while pressed")
{
    ButtonFixture fixture;
    fixture.RunFrame({MoveInside(), MouseDown()});
    fixture.button->Get<Button>().interactable = false;
    fixture.RunFrame({MouseUp()});
    CHECK_FALSE(fixture.IsClicked());
    CHECK(fixture.GetVisualState() == SelectableVisualState::Disabled);
    fixture.RunFrame();
    CHECK_FALSE(fixture.IsClicked());
}

TEST_CASE("ui button: fade is linear")
{
    ButtonFixture fixture({.frame_seconds = FADE_FRAME_SECONDS, .button = FadeButton()});
    CheckFade(fixture.GetTint(), 1.0f);
    fixture.RunFrame({MoveInside()});
    for (const float expected : {0.75f, 0.5f, 0.25f, 0.0f, 0.0f})
    {
        CheckFade(fixture.GetTint(), expected);
        fixture.RunFrame();
    }
}

TEST_CASE("ui button: fade restarts from the current color")
{
    ButtonFixture fixture({.frame_seconds = FADE_FRAME_SECONDS, .button = FadeButton()});
    FadeToHalf(fixture);
    fixture.RunFrame({MoveOutside()});
    for (const float expected : {0.625f, 0.75f, 0.875f, 1.0f})
    {
        CheckFade(fixture.GetTint(), expected);
        fixture.RunFrame();
    }
}

TEST_CASE("ui button: fade ignores time scale")
{
    ButtonFixture fixture({.frame_seconds = FADE_FRAME_SECONDS, .button = FadeButton()});
    fixture.runner->GetGameClock().SetTimeScale(0.0f);
    fixture.RunFrame({MoveInside()});
    for (const float expected : {0.75f, 0.5f, 0.25f, 0.0f})
    {
        CheckFade(fixture.GetTint(), expected);
        fixture.RunFrame();
    }
}

TEST_CASE("ui button: zero duration is immediate")
{
    for (const float fade_duration : {0.0f, -1.0f})
    {
        CAPTURE(fade_duration);
        ButtonFixture fixture({.frame_seconds = FADE_FRAME_SECONDS, .button = FadeButton(fade_duration)});
        fixture.RunFrame({MoveInside()});
        const Color tint = fixture.GetTint();
        CHECK_FALSE(std::isnan(tint.r));
        CHECK_FALSE(std::isnan(tint.a));
        CHECK(tint == Color{0.0f, 0.0f, 0.0f, 0.0f});
    }
}

TEST_CASE("ui button: longer duration after arrival keeps the color")
{
    // 0.1 秒で着いたあとに 1.0 秒へ、すぐに変わったあとに 0.1 秒へ延ばす。
    for (const auto& [before, after] : {std::pair{0.1f, 1.0f}, std::pair{0.0f, 0.1f}})
    {
        CAPTURE(before);
        CAPTURE(after);
        ButtonFixture fixture({.frame_seconds = FADE_FRAME_SECONDS, .button = FadeButton(before)});
        fixture.RunFrame({MoveInside()});
        for (int frame = 0; frame < 5; ++frame)
        {
            fixture.RunFrame();
        }
        CHECK(fixture.GetTint() == Color{0.0f, 0.0f, 0.0f, 0.0f});
        fixture.button->Get<Button>().fade_duration = after;
        for (int frame = 0; frame < 3; ++frame)
        {
            fixture.RunFrame();
            CHECK(fixture.GetTint() == Color{0.0f, 0.0f, 0.0f, 0.0f});
        }
    }
}

TEST_CASE("ui button: pause holds the color")
{
    ButtonFixture fixture({.frame_seconds = FADE_FRAME_SECONDS, .button = FadeButton()});
    FadeToHalf(fixture);
    fixture.controller.SetState(PlayState::Paused);
    for (int frame = 0; frame < 3; ++frame)
    {
        fixture.RunFrame();
        CheckFade(fixture.GetTint(), 0.5f);
    }
    fixture.controller.SetState(PlayState::Playing);
    fixture.RunFrame();
    CheckFade(fixture.GetTint(), 0.25f);
}

TEST_CASE("ui button: step advances the color")
{
    ButtonFixture fixture({.frame_seconds = FADE_FRAME_SECONDS, .button = FadeButton()});
    FadeToHalf(fixture);
    fixture.controller.SetState(PlayState::Paused);
    fixture.controller.RequestStep();
    fixture.RunFrame();
    REQUIRE(fixture.play_input.play_state == PlayState::Paused);
    // コマ送りの経過時間は 1/60 秒。0.5 − (1/60) / 0.1。
    CheckFade(fixture.GetTint(), 0.33333f);
    fixture.RunFrame();
    CheckFade(fixture.GetTint(), 0.33333f);
}

TEST_CASE("ui button: stopped color is immediate")
{
    Button settings;
    settings.normal_color = {1.0f, 1.0f, 1.0f, 1.0f};
    settings.disabled_color = {0.0f, 0.0f, 0.0f, 0.0f};
    ButtonFixture fixture({.frame_seconds = FADE_FRAME_SECONDS, .button = settings, .state = PlayState::Stopped});
    fixture.RunFrame({MoveInside()});
    CHECK(fixture.GetVisualState() == SelectableVisualState::Normal);
    CheckFade(fixture.GetTint(), 1.0f);
    fixture.button->Get<Button>().interactable = false;
    fixture.RunFrame();
    CHECK(fixture.GetVisualState() == SelectableVisualState::Disabled);
    CheckFade(fixture.GetTint(), 0.0f);
}

TEST_CASE("ui button: no play input is treated as stopped")
{
    Button settings;
    settings.normal_color = {1.0f, 1.0f, 1.0f, 1.0f};
    settings.disabled_color = {0.0f, 0.0f, 0.0f, 0.0f};
    ButtonFixture fixture({.frame_seconds = FADE_FRAME_SECONDS, .button = settings, .passes_input = false});
    fixture.RunFrame();
    CHECK(fixture.GetVisualState() == SelectableVisualState::Normal);
    CheckFade(fixture.GetTint(), 1.0f);
    CHECK_FALSE(fixture.IsClicked());
    fixture.button->Get<Button>().interactable = false;
    fixture.RunFrame();
    CHECK(fixture.GetVisualState() == SelectableVisualState::Disabled);
    CheckFade(fixture.GetTint(), 0.0f);
    CHECK_FALSE(fixture.IsClicked());
}

TEST_CASE("ui button: active selectable covers the release frame")
{
    {
        ButtonFixture fixture;
        const SDEngine::Scene::UiPointer& pointer = fixture.play_input.ui_pointer;
        fixture.RunFrame({MoveInside(), MouseDown()});
        CHECK(pointer.active_selectable == fixture.button->GetGuid());
        fixture.RunFrame({MouseUp()});
        CHECK(pointer.active_selectable == fixture.button->GetGuid());
        CHECK(pointer.pressed_selectable == Guid{});
        fixture.RunFrame();
        CHECK(pointer.active_selectable == Guid{});
    }
    {
        ButtonFixture fixture;
        const SDEngine::Scene::UiPointer& pointer = fixture.play_input.ui_pointer;
        fixture.RunFrame({MoveInside(), MouseDown(), MouseUp()});
        CHECK(pointer.active_selectable == fixture.button->GetGuid());
        CHECK(pointer.has_press_started);
        fixture.RunFrame();
        CHECK(pointer.active_selectable == Guid{});
        CHECK_FALSE(pointer.has_press_started);
    }
}

TEST_CASE("ui button: inactive frame clears the press marks")
{
    enum class Break
    {
        Pause,
        Stop,
        LoseFocus,
    };
    for (const Break kind : {Break::Pause, Break::Stop, Break::LoseFocus})
    {
        CAPTURE(static_cast<int>(kind));
        ButtonFixture fixture;
        const SDEngine::Scene::UiPointer& pointer = fixture.play_input.ui_pointer;
        const Guid button = fixture.button->GetGuid();
        fixture.RunFrame({MoveInside(), MouseDown()});
        CHECK(pointer.active_selectable == button);
        CHECK(pointer.has_press_started);

        if (kind == Break::Pause)
        {
            fixture.controller.SetState(PlayState::Paused);
            fixture.RunFrame();
        }
        else if (kind == Break::Stop)
        {
            fixture.controller.SetState(PlayState::Stopped);
            fixture.RunFrame();
        }
        else
        {
            fixture.RunFrame({FocusEvent(false)});
        }
        CHECK(pointer.active_selectable == Guid{});
        CHECK_FALSE(pointer.has_press_started);
        CHECK(pointer.pressed_selectable == (kind == Break::Pause ? button : Guid{}));

        if (kind == Break::Pause)
        {
            CHECK(fixture.GetVisualState() == SelectableVisualState::Pressed);
            fixture.controller.SetState(PlayState::Playing);
            fixture.RunFrame();
            CHECK(pointer.active_selectable == button);
            CHECK_FALSE(pointer.has_press_started);
        }
        else
        {
            CHECK(fixture.GetVisualState() == SelectableVisualState::Normal);
        }
    }
}

TEST_CASE("ui button: removed while pressed")
{
    enum class Change
    {
        DestroyEntity,
        RemoveButton,
        DeactivateSelf,
        DeactivateParent,
        ReplaceScene,
    };
    for (const Change change : {Change::DestroyEntity, Change::RemoveButton, Change::DeactivateSelf,
                                Change::DeactivateParent, Change::ReplaceScene})
    {
        CAPTURE(static_cast<int>(change));
        ButtonFixture fixture;
        SDEngine::Tests::UiSceneFixture other;
        fixture.RunFrame({MoveInside(), MouseDown()});
        REQUIRE(fixture.play_input.ui_pointer.pressed_selectable == fixture.button->GetGuid());

        SDEngine::Scene::Scene* scene = &fixture.ui.scene;
        switch (change)
        {
        case Change::DestroyEntity:
            fixture.ui.scene.DestroyEntity(*fixture.button);
            break;
        case Change::RemoveButton:
            fixture.button->Remove<Button>();
            break;
        case Change::DeactivateSelf:
            fixture.button->Get<EntityInfo>().is_active = false;
            break;
        case Change::DeactivateParent:
            fixture.canvas->Get<EntityInfo>().is_active = false;
            break;
        case Change::ReplaceScene:
            scene = &other.scene;
            break;
        }
        const bool has_button = change != Change::DestroyEntity;

        // 押したままの 1 フレーム。
        fixture.RunFrameOn(*scene);
        CHECK_FALSE(fixture.IsLeftVisible());
        CHECK_FALSE((has_button && fixture.IsClicked()));
        // 非アクティブにした Button は、配置の結果が変わってから 1 フレームあとに、押していない扱いになる。
        fixture.RunFrameOn(*scene);
        CHECK_FALSE(fixture.IsLeftVisible());
        CHECK(fixture.play_input.ui_pointer.pressed_selectable == Guid{});

        fixture.Inject({MouseUp()});
        fixture.RunFrameOn(*scene);
        CHECK_FALSE(fixture.IsLeftVisible());
        CHECK_FALSE((has_button && fixture.IsClicked()));
        if (change == Change::RemoveButton)
        {
            CHECK_FALSE(fixture.button->Has<SelectableState>());
        }
    }
}

TEST_CASE("ui button: script reads the click in the same frame")
{
    int simulation_clicks = 0;
    int initialization_clicks = 0;
    ButtonOptions options;
    options.extra_systems.push_back(MakeCounter("ClickCounter", FrameTiming::Simulation, &simulation_clicks, {}));
    // 名前の順で UI のシステムより前に並ぶ、入力を読むシステム。UI のシステムが先に動くことを見る。
    options.extra_systems.push_back(MakeCounter("AClickReader", FrameTiming::Initialization, &initialization_clicks,
                                                {.after = {"PlayInputSystem"}}));
    ButtonFixture fixture(std::move(options));
    fixture.ClickInside();
    CHECK(simulation_clicks == 1);
    CHECK(initialization_clicks == 1);
    fixture.RunFrame();
    CHECK(simulation_clicks == 1);
    CHECK(initialization_clicks == 1);
}

TEST_CASE("ui button: helpers are false without the state")
{
    ButtonFixture fixture;
    REQUIRE_FALSE(fixture.canvas->Has<SelectableState>());
    CHECK_FALSE(WasClicked(*fixture.canvas));
    CHECK_FALSE(WasChangedByUser(*fixture.canvas));
    CHECK_FALSE(WasChangedByUser(*fixture.button));
    const Entity destroyed = *fixture.button;
    fixture.ui.scene.DestroyEntity(destroyed);
    CHECK_FALSE(WasClicked(destroyed));
    CHECK_FALSE(WasChangedByUser(destroyed));
}

TEST_CASE("ui button: steady frame does not allocate")
{
    for (const SelectableVisualState state :
         {SelectableVisualState::Normal, SelectableVisualState::Highlighted, SelectableVisualState::Pressed})
    {
        CAPTURE(static_cast<int>(state));
        ButtonFixture fixture;
        if (state != SelectableVisualState::Normal)
        {
            fixture.Inject({MoveInside()});
        }
        if (state == SelectableVisualState::Pressed)
        {
            fixture.Inject({MouseDown()});
        }
        for (int frame = 0; frame < 3; ++frame)
        {
            fixture.RunFrame();
        }
        const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
        fixture.RunFrame();
        CHECK(SDEngine::Tests::GetThreadAllocationCount() == before);
        CHECK(fixture.GetVisualState() == state);
    }
}

TEST_CASE("ui button: source color is unchanged")
{
    ButtonFixture fixture;
    fixture.button->Get<Image>().color = {0.5f, 0.25f, 1.0f, 1.0f};
    fixture.RunFrame();
    const Color before = fixture.button->Read<Image>().color;
    const auto digest_before = SDEngine::Scene::ComputeSceneDigest(fixture.ui.scene);
    fixture.RunFrame({MoveInside(), MouseDown()});
    // 色が変わるフレームを通ったことを確かめる。
    REQUIRE(fixture.GetTint() == Button{}.pressed_color);
    CHECK(fixture.button->Read<Image>().color == before);
    CHECK(SDEngine::Scene::ComputeSceneDigest(fixture.ui.scene) == digest_before);
    fixture.RunFrame({MouseUp()});
    CHECK(fixture.button->Read<Image>().color == before);
    CHECK(SDEngine::Scene::ComputeSceneDigest(fixture.ui.scene) == digest_before);
}

TEST_CASE("ui button: empty target graphic")
{
    enum class Target
    {
        Empty,
        Missing,
        NoGraphic,
    };
    for (const Target target : {Target::Empty, Target::Missing, Target::NoGraphic})
    {
        CAPTURE(static_cast<int>(target));
        ButtonFixture fixture;
        Guid guid;
        if (target == Target::Missing)
        {
            guid = TestGuid(9999);
        }
        else if (target == Target::NoGraphic)
        {
            guid = fixture.canvas->GetGuid();
        }
        fixture.button->Get<Button>().target_graphic = {guid};
        fixture.RunFrame();
        // 前のフレームまで掛けていた色は、元に戻して消す。
        CHECK_FALSE(fixture.button->Has<UiGraphicTint>());
        CHECK_FALSE(fixture.canvas->Has<UiGraphicTint>());
        fixture.ClickInside();
        CHECK(fixture.IsClicked());
        CHECK_FALSE(fixture.canvas->Has<UiGraphicTint>());
    }
}

TEST_CASE("ui button: fields round trip")
{
    REQUIRE(SDEngine::Scene::ComponentRegistry::Get().Find("Button").has_value());

    SDEngine::Scene::Scene scene;
    const Guid guid = TestGuid(1);
    Entity entity = *scene.CreateEntity(guid);
    entity.Add(EntityInfo{.name = "button"});
    entity.Add(SDEngine::Scene::Transform{});
    entity.Add(RectTransform{});
    Button button;
    button.enabled = false;
    button.interactable = false;
    button.target_graphic = {guid};
    button.normal_color = {0.125f, 0.25f, 0.375f, 0.5f};
    button.highlighted_color = {0.25f, 0.375f, 0.5f, 0.625f};
    button.pressed_color = {0.375f, 0.5f, 0.625f, 0.75f};
    button.disabled_color = {0.5f, 0.625f, 0.75f, 0.875f};
    button.fade_duration = 0.25f;
    entity.Add(button);

    const auto text = SDEngine::Scene::WriteSceneYaml(scene);
    REQUIRE(text.has_value());
    CAPTURE(*text);
    for (const char* name :
         {"--- !u!114 ", "m_TypeName: \"Button\"", "m_Enabled:", "m_Interactable:", "m_TargetGraphic:",
          "m_NormalColor:", "m_HighlightedColor:", "m_PressedColor:", "m_DisabledColor:", "m_FadeDuration:"})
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
    REQUIRE(loaded_entity->Has<Button>());
    const Button& read = loaded_entity->Read<Button>();
    CHECK(read.enabled == button.enabled);
    CHECK(read.interactable == button.interactable);
    CHECK(read.target_graphic == button.target_graphic);
    CHECK(read.normal_color == button.normal_color);
    CHECK(read.highlighted_color == button.highlighted_color);
    CHECK(read.pressed_color == button.pressed_color);
    CHECK(read.disabled_color == button.disabled_color);
    CHECK(read.fade_duration == button.fade_duration);

    // 既定の値は、Unity の既定の色（sRGB の 255、245、200、200 とアルファ 128）をリニアに直した値。
    const Button defaults;
    CHECK(defaults.enabled);
    CHECK(defaults.interactable);
    CHECK(defaults.target_graphic == SDEngine::EntityRef{});
    CHECK(defaults.normal_color == Color{1.0f, 1.0f, 1.0f, 1.0f});
    CHECK(defaults.highlighted_color == Color{0.913099f, 0.913099f, 0.913099f, 1.0f});
    CHECK(defaults.pressed_color == Color{0.577580f, 0.577580f, 0.577580f, 1.0f});
    CHECK(defaults.disabled_color == Color{0.577580f, 0.577580f, 0.577580f, 0.501961f});
    CHECK(defaults.fade_duration == 0.1f);
}
