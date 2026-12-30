#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "Core/TaskScheduler.h"
#include "EditorLink/UiSceneFixture.h"
#include "Scene/Input.h"
#include "Scene/KeyCode.h"
#include "Scene/PlayController.h"
#include "Scene/PlayInput.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"
#include "Scene/SystemTestHelpers.h"
#include "Scene/UI/UiHitTest.h"
#include "Scene/UI/Text.h"
#include "Scene/UI/UiInputRect.h"

// マウスの位置にある UI を探し、UI が使ったマウスのボタンとホイールをスクリプトから隠す。
// 入力は InputCollector に入れ、登録されたシステムをランタイムと同じ SystemRunner で 1 フレームずつ回す。
namespace
{
    using SDEngine::FrameTiming;
    using SDEngine::Guid;
    using SDEngine::InputEvent;
    using SDEngine::InputEventType;
    using SDEngine::MouseButton;
    using SDEngine::Asset::InputAxis;
    using SDEngine::Asset::InputAxisType;
    using SDEngine::Scene::Canvas;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::Image;
    using SDEngine::Scene::Input;
    using SDEngine::Scene::KeyCode;
    using SDEngine::Scene::PlayInput;
    using SDEngine::Scene::PlayState;
    using SDEngine::Scene::RectTransform;
    using SDEngine::Scene::Transform;
    using SDEngine::Scene::UiInputRect;
    using SDEngine::Scene::UiLayoutResult;
    using SDEngine::Scene::UiScreenSize;

    constexpr int32_t LEFT = 0x01;
    constexpr int32_t RIGHT = 0x02;
    constexpr int32_t MIDDLE = 0x04;
    constexpr int32_t SPACE = 0x20;
    constexpr std::array<int32_t, 3> BUTTON_KEYS = {LEFT, RIGHT, MIDDLE};
    constexpr std::array<MouseButton, 3> BUTTONS = {MouseButton::Left, MouseButton::Right, MouseButton::Middle};
    constexpr std::array<const char*, 3> BUTTON_AXES = {"Button0", "Button1", "Button2"};
    constexpr std::array<const char*, 3> BUTTON_NAMES = {"mouse 0", "mouse 1", "mouse 2"};

    // Z のまわりに 90 度。
    constexpr SDEngine::Quaternion QUARTER_TURN_Z{0.0f, 0.0f, 0.70710678f, 0.70710678f};

    InputEvent FocusEvent(bool focused)
    {
        return {.type = focused ? InputEventType::FocusGained : InputEventType::FocusLost};
    }

    InputEvent KeyDown(int32_t key)
    {
        return {.type = InputEventType::KeyDown, .key = key};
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

    InputEvent Wheel(float steps)
    {
        return {.type = InputEventType::MouseWheel, .wheel = steps};
    }

    // アンカーは左下。center は Anchored Position。
    RectTransform Rect(float center_x, float center_y, float width, float height)
    {
        return {.anchor_min = {0.0f, 0.0f},
                .anchor_max = {0.0f, 0.0f},
                .anchored_position = {center_x, center_y},
                .size_delta = {width, height}};
    }

    // 画面の中央の 100 × 100。
    RectTransform CenterRect()
    {
        return Rect(200.0f, 150.0f, 100.0f, 100.0f);
    }

    InputAxis ButtonAxis(const char* name, const char* positive, float sensitivity = 3.0f, float gravity = 3.0f)
    {
        return {
            .name = name, .positive_button = positive, .gravity = gravity, .dead = 0.0f, .sensitivity = sensitivity};
    }

    // 画面は 400 × 300、倍率 1。再生中で、フォーカスを持った状態から始める。
    struct PointerFixture
    {
        explicit PointerFixture(float frame_seconds = 0.125f) : frame_seconds(frame_seconds)
        {
            std::vector<SDEngine::Scene::SystemDesc> table;
            for (const char* name : {"PlayInputSystem", "UiPointerSystem", "UiLayoutSystem"})
            {
                const auto desc = SDEngine::Scene::SystemRegistry::Get().Find(name);
                REQUIRE(desc.has_value());
                table.push_back(desc->get());
            }
            const auto schedule = SDEngine::Scene::BuildSchedule(table);
            REQUIRE(schedule.has_value());
            this->runner.emplace(*schedule);
            this->controller.SetState(PlayState::Playing);
            this->ui.scene.SetUiScreenSize(UiScreenSize{400, 300});
            this->Inject({FocusEvent(true)});
        }

        void Inject(std::initializer_list<InputEvent> events)
        {
            this->play_input.collector.Collect(events);
        }

        void RunFrame()
        {
            this->scheduler.BeginFrame();
            this->play_input.play_state = this->controller.GetState();
            this->runner->Run(this->ui.scene, this->controller.BeginFrame(), this->frame_seconds, &this->play_input);
        }

        void RunFrame(std::initializer_list<InputEvent> events)
        {
            this->Inject(events);
            this->RunFrame();
        }

        // マウスを動かして 1 フレーム回し、その位置の UI を返す。
        Guid HitAt(float x, float y)
        {
            this->RunFrame({MoveTo(x, y)});
            REQUIRE(this->play_input.readable);
            return this->play_input.ui_pointer.hit;
        }

        Entity MakeImage(Entity parent, const RectTransform& rect = CenterRect(), const Transform& transform = {},
                         const Image& image = {})
        {
            Entity entity = this->ui.MakeRect(parent, rect, transform);
            entity.Add(image);
            return entity;
        }

        [[nodiscard]] Input GetInput() const
        {
            return Input(&this->play_input);
        }

        [[nodiscard]] bool IsLeftVisible() const
        {
            return this->play_input.down.Test(LEFT) || this->play_input.pressed.Test(LEFT) ||
                   this->play_input.released.Test(LEFT) || this->GetInput().GetMouseButton(0) ||
                   this->GetInput().GetMouseButtonDown(0) || this->GetInput().GetMouseButtonUp(0);
        }

        float frame_seconds;
        SDEngine::TaskScheduler scheduler;
        std::optional<SDEngine::Scene::SystemRunner> runner;
        SDEngine::Tests::UiSceneFixture ui;
        SDEngine::Scene::PlayController controller;
        PlayInput play_input;
    };

    // Canvas と、中央の Image を 1 つ置いて、配置を作ったところ。
    struct OneImageFixture : PointerFixture
    {
        explicit OneImageFixture(float frame_seconds = 0.125f) : PointerFixture(frame_seconds)
        {
            this->image = this->MakeImage(this->ui.MakeCanvas());
            this->RunFrame();
            REQUIRE(this->image->Has<UiLayoutResult>());
        }

        std::optional<Entity> image;
    };

    bool Near(float actual, float expected)
    {
        return std::abs(actual - expected) <= 0.0001f;
    }
}

TEST_CASE("ui pointer: front target wins")
{
    PointerFixture fixture;
    const Entity canvas = fixture.ui.MakeCanvas();
    fixture.MakeImage(canvas);
    const Entity front = fixture.MakeImage(canvas);
    fixture.RunFrame();
    CHECK(fixture.HitAt(200.0f, 150.0f) == front.GetGuid());
}

TEST_CASE("ui pointer: sort order beats hierarchy")
{
    PointerFixture fixture;
    const Entity raised = fixture.MakeImage(fixture.ui.MakeCanvas(Canvas{.sorting_order = 1}));
    fixture.MakeImage(fixture.ui.MakeCanvas());
    fixture.RunFrame();
    CHECK(fixture.HitAt(200.0f, 150.0f) == raised.GetGuid());
}

TEST_CASE("ui pointer: rotated and scaled target")
{
    PointerFixture fixture;
    // 画面では、幅 40、高さ 200 になる。
    const Entity image =
        fixture.MakeImage(fixture.ui.MakeCanvas(), Rect(200.0f, 150.0f, 100.0f, 20.0f),
                          Transform{.local_rotation = QUARTER_TURN_Z, .local_scale = {2.0f, 2.0f, 2.0f}});
    fixture.RunFrame();
    CHECK(fixture.HitAt(200.0f, 60.0f) == image.GetGuid());
    CHECK(fixture.HitAt(280.0f, 150.0f) == Guid{});
}

TEST_CASE("ui pointer: ignored targets")
{
    PointerFixture fixture;
    const Entity back = fixture.MakeImage(fixture.ui.MakeCanvas());
    std::optional<Entity> front;
    SUBCASE("raycast target is off")
    {
        front = fixture.MakeImage(fixture.ui.MakeCanvas(), CenterRect(), {}, Image{.raycast_target = false});
    }
    SUBCASE("image is disabled")
    {
        front = fixture.MakeImage(fixture.ui.MakeCanvas(), CenterRect(), {}, Image{.enabled = false});
    }
    SUBCASE("entity is inactive")
    {
        front = fixture.MakeImage(fixture.ui.MakeCanvas());
        front->Remove<SDEngine::Scene::EntityInfo>();
        front->Add(SDEngine::Scene::EntityInfo{.is_active = false});
    }
    SUBCASE("canvas is disabled")
    {
        front = fixture.MakeImage(fixture.ui.MakeCanvas(Canvas{.enabled = false}));
    }
    fixture.RunFrame();
    REQUIRE(front->Has<UiLayoutResult>());
    CHECK(fixture.HitAt(200.0f, 150.0f) == back.GetGuid());
}

TEST_CASE("ui pointer: text blocks too")
{
    PointerFixture fixture;
    const Entity canvas = fixture.ui.MakeCanvas();
    fixture.MakeImage(canvas);
    Entity text = fixture.ui.MakeRect(canvas, CenterRect());
    text.Add(SDEngine::Scene::Text{});
    fixture.RunFrame();
    CHECK(fixture.HitAt(200.0f, 150.0f) == text.GetGuid());
}

TEST_CASE("ui pointer: zero alpha image still blocks")
{
    PointerFixture fixture;
    const Entity canvas = fixture.ui.MakeCanvas();
    fixture.MakeImage(canvas);
    const Entity clear = fixture.MakeImage(canvas, CenterRect(), {}, Image{.color = {1.0f, 1.0f, 1.0f, 0.0f}});
    fixture.RunFrame();
    fixture.RunFrame({MoveTo(200.0f, 150.0f), MouseDown()});
    REQUIRE(fixture.play_input.readable);
    CHECK(fixture.play_input.ui_pointer.hit == clear.GetGuid());
    CHECK_FALSE(fixture.play_input.down.Test(LEFT));
}

TEST_CASE("ui pointer: flattened target is never hit")
{
    PointerFixture fixture;
    std::optional<Entity> image;
    SUBCASE("zero scale on one axis")
    {
        image = fixture.MakeImage(fixture.ui.MakeCanvas(), CenterRect(), Transform{.local_scale = {0.0f, 1.0f, 1.0f}});
    }
    SUBCASE("zero width")
    {
        image = fixture.MakeImage(fixture.ui.MakeCanvas(), Rect(200.0f, 150.0f, 0.0f, 50.0f));
    }
    fixture.RunFrame();
    REQUIRE(image->Has<UiLayoutResult>());
    CHECK(fixture.HitAt(200.0f, 150.0f) == Guid{});
}

TEST_CASE("ui pointer: edges are half open")
{
    PointerFixture fixture;
    // 画面の左上の 100 × 100。
    const Entity image = fixture.MakeImage(fixture.ui.MakeCanvas(), Rect(50.0f, 250.0f, 100.0f, 100.0f));
    fixture.RunFrame();
    CHECK(fixture.HitAt(0.0f, 0.0f) == image.GetGuid());
    CHECK(fixture.HitAt(99.0f, 99.0f) == image.GetGuid());
    CHECK(fixture.HitAt(100.0f, 50.0f) == Guid{});
    CHECK(fixture.HitAt(50.0f, 100.0f) == Guid{});
}

TEST_CASE("ui pointer: display size is converted to the render size")
{
    PointerFixture fixture;
    fixture.ui.scene.SetUiScreenSize(UiScreenSize{1280, 720});
    const Entity image = fixture.MakeImage(fixture.ui.MakeCanvas(), Rect(320.0f, 180.0f, 100.0f, 100.0f));
    fixture.RunFrame();
    fixture.ui.scene.SetUiInputRect(UiInputRect{100.0f, 50.0f, 640.0f, 360.0f});
    CHECK(fixture.HitAt(260.0f, 320.0f) == image.GetGuid());
    fixture.ui.scene.SetUiInputRect(UiInputRect{});
    CHECK(fixture.HitAt(320.0f, 540.0f) == image.GetGuid());
}

TEST_CASE("ui pointer: canvas scale is applied")
{
    PointerFixture fixture;
    fixture.ui.scene.SetUiScreenSize(UiScreenSize{1280, 720});
    Entity canvas = fixture.ui.MakeCanvas();
    canvas.Add(SDEngine::Scene::CanvasScaler{.ui_scale_mode = SDEngine::Scene::CanvasScaleMode::ScaleWithScreenSize,
                                             .reference_resolution = {1920.0f, 1080.0f}});
    const Entity image = fixture.MakeImage(canvas, Rect(480.0f, 270.0f, 30.0f, 30.0f));
    fixture.RunFrame();
    CHECK(fixture.HitAt(320.0f, 540.0f) == image.GetGuid());
}

TEST_CASE("ui pointer: letterbox is not a hit")
{
    PointerFixture fixture;
    fixture.ui.scene.SetUiScreenSize(UiScreenSize{1280, 720});
    fixture.ui.scene.SetUiInputRect(UiInputRect{100.0f, 50.0f, 640.0f, 360.0f});
    const Entity image = fixture.MakeImage(fixture.ui.MakeCanvas(), Rect(640.0f, 360.0f, 1280.0f, 720.0f));
    fixture.RunFrame();
    REQUIRE(image.Has<UiLayoutResult>());
    CHECK(fixture.HitAt(50.0f, 200.0f) == Guid{});
    CHECK(fixture.play_input.ui_pointer.screen_position == SDEngine::Vector2{-100.0f, 300.0f});
}

TEST_CASE("ui pointer: pressing on ui hides mouse input")
{
    for (size_t index = 0; index < BUTTONS.size(); ++index)
    {
        for (const bool has_image : {true, false})
        {
            CAPTURE(index);
            CAPTURE(has_image);
            PointerFixture fixture;
            fixture.play_input.axis_settings.axes = {
                ButtonAxis(BUTTON_AXES[0], BUTTON_NAMES[0]),
                ButtonAxis(BUTTON_AXES[1], BUTTON_NAMES[1]),
                ButtonAxis(BUTTON_AXES[2], BUTTON_NAMES[2]),
                {.name = "Wheel", .sensitivity = 1.0f, .type = InputAxisType::MouseMovement, .axis = 2}};
            const Entity canvas = fixture.ui.MakeCanvas();
            if (has_image)
            {
                fixture.MakeImage(canvas);
            }
            fixture.RunFrame();
            fixture.RunFrame({MoveTo(197.0f, 146.0f)});

            const int32_t key = BUTTON_KEYS[index];
            const int32_t number = static_cast<int32_t>(index);
            const KeyCode code = static_cast<KeyCode>(key);
            const char* axis = BUTTON_AXES[index];
            const PlayInput& input = fixture.play_input;
            const Input api = fixture.GetInput();

            fixture.RunFrame({MoveTo(200.0f, 150.0f), MouseDown(BUTTONS[index]), Wheel(1.0f)});
            REQUIRE(input.readable);
            CHECK(input.mouse_position == SDEngine::Float2{200.0f, 150.0f});
            CHECK(input.mouse_delta == SDEngine::Int2{3, 4});
            CHECK(api.GetMouseButton(number) == !has_image);
            CHECK(api.GetMouseButtonDown(number) == !has_image);
            CHECK(api.GetKey(code) == !has_image);
            CHECK(api.GetKeyDown(code) == !has_image);
            CHECK(api.GetButton(axis) == !has_image);
            CHECK(api.GetButtonDown(axis) == !has_image);
            CHECK_FALSE(api.GetMouseButtonUp(number));
            CHECK_FALSE(api.GetKeyUp(code));
            CHECK_FALSE(api.GetButtonUp(axis));
            CHECK(input.down.Test(key) == !has_image);
            CHECK(input.pressed.Test(key) == !has_image);
            CHECK_FALSE(input.released.Test(key));
            CHECK(input.right_button == (!has_image && key == RIGHT));
            CHECK(input.wheel_steps == (has_image ? 0.0f : 1.0f));
            CHECK((api.GetAxis("Wheel") == 0.0f) == has_image);
            CHECK(api.GetAxisRaw(axis) == (has_image ? 0.0f : 1.0f));
            CHECK((api.GetAxis(axis) == 0.0f) == has_image);

            fixture.RunFrame({MouseUp(BUTTONS[index])});
            REQUIRE(input.readable);
            CHECK(input.mouse_position == SDEngine::Float2{200.0f, 150.0f});
            CHECK(input.mouse_delta == SDEngine::Int2{0, 0});
            CHECK(api.GetMouseButtonUp(number) == !has_image);
            CHECK(api.GetKeyUp(code) == !has_image);
            CHECK(api.GetButtonUp(axis) == !has_image);
            CHECK(input.released.Test(key) == !has_image);
            CHECK_FALSE(api.GetMouseButton(number));
            CHECK_FALSE(api.GetMouseButtonDown(number));
            CHECK_FALSE(api.GetKey(code));
            CHECK_FALSE(api.GetKeyDown(code));
            CHECK_FALSE(api.GetButton(axis));
            CHECK_FALSE(api.GetButtonDown(axis));
            CHECK_FALSE(input.down.Test(key));
            CHECK_FALSE(input.pressed.Test(key));
            CHECK_FALSE(input.right_button);
            CHECK(input.wheel_steps == 0.0f);
            CHECK(api.GetAxis("Wheel") == 0.0f);
            CHECK(api.GetAxisRaw(axis) == 0.0f);
            if (has_image)
            {
                CHECK(api.GetAxis(axis) == 0.0f);
            }
        }
    }
}

TEST_CASE("ui pointer: hidden axis falls back by gravity")
{
    OneImageFixture fixture(0.1f);
    fixture.play_input.axis_settings.axes = {ButtonAxis("Fire", "mouse 0", 3.0f, 1.0f)};
    const Input api = fixture.GetInput();

    fixture.RunFrame({MoveTo(10.0f, 10.0f), MouseDown()});
    CHECK(Near(api.GetAxis("Fire"), 0.3f));
    CHECK(api.GetAxisRaw("Fire") == 1.0f);
    fixture.RunFrame();
    CHECK(Near(api.GetAxis("Fire"), 0.6f));
    CHECK(api.GetAxisRaw("Fire") == 1.0f);
    fixture.RunFrame({MouseUp()});
    CHECK(Near(api.GetAxis("Fire"), 0.5f));
    CHECK(api.GetAxisRaw("Fire") == 0.0f);
    fixture.RunFrame({MoveTo(200.0f, 150.0f), MouseDown()});
    CHECK(Near(api.GetAxis("Fire"), 0.4f));
    CHECK(api.GetAxisRaw("Fire") == 0.0f);
    fixture.RunFrame();
    CHECK(Near(api.GetAxis("Fire"), 0.3f));
    CHECK(api.GetAxisRaw("Fire") == 0.0f);
}

TEST_CASE("ui pointer: keyboard part of a shared axis stays")
{
    std::array<float, 2> values{};
    for (const bool presses_mouse : {false, true})
    {
        CAPTURE(presses_mouse);
        OneImageFixture fixture;
        InputAxis axis = ButtonAxis("Fire", "mouse 0");
        axis.alt_positive_button = "space";
        fixture.play_input.axis_settings.axes = {axis};
        fixture.RunFrame({KeyDown(SPACE), MoveTo(200.0f, 150.0f)});
        if (presses_mouse)
        {
            fixture.Inject({MouseDown()});
        }
        fixture.RunFrame();
        REQUIRE(fixture.play_input.readable);
        CHECK_FALSE(fixture.play_input.down.Test(LEFT));
        CHECK(fixture.GetInput().GetAxisRaw("Fire") == 1.0f);
        values[presses_mouse ? 1 : 0] = fixture.GetInput().GetAxis("Fire");
    }
    CHECK(values[0] == 0.75f);
    CHECK(values[1] == values[0]);
}

TEST_CASE("ui pointer: capture lasts until release")
{
    OneImageFixture fixture;
    fixture.RunFrame({MoveTo(200.0f, 150.0f), MouseDown()});
    REQUIRE(fixture.play_input.readable);
    CHECK_FALSE(fixture.IsLeftVisible());
    fixture.RunFrame({MoveTo(10.0f, 10.0f)});
    CHECK(fixture.play_input.ui_pointer.hit == Guid{});
    CHECK_FALSE(fixture.IsLeftVisible());
    fixture.RunFrame({MouseUp()});
    CHECK_FALSE(fixture.IsLeftVisible());
    fixture.RunFrame();
    CHECK_FALSE(fixture.IsLeftVisible());
    fixture.RunFrame({MouseDown()});
    CHECK(fixture.play_input.pressed.Test(LEFT));
    CHECK(fixture.GetInput().GetMouseButtonDown(0));
}

TEST_CASE("ui pointer: press outside stays visible")
{
    OneImageFixture fixture;
    fixture.RunFrame({MoveTo(10.0f, 10.0f), MouseDown()});
    CHECK(fixture.play_input.pressed.Test(LEFT));
    CHECK(fixture.GetInput().GetMouseButtonDown(0));
    fixture.RunFrame({MoveTo(200.0f, 150.0f)});
    CHECK(fixture.play_input.ui_pointer.hit == fixture.image->GetGuid());
    CHECK(fixture.play_input.down.Test(LEFT));
    CHECK(fixture.GetInput().GetMouseButton(0));
    fixture.RunFrame({MouseUp()});
    CHECK(fixture.play_input.released.Test(LEFT));
    CHECK(fixture.GetInput().GetMouseButtonUp(0));
}

TEST_CASE("ui pointer: buttons are captured one by one")
{
    OneImageFixture fixture;
    fixture.RunFrame({MoveTo(10.0f, 10.0f), MouseDown(MouseButton::Right)});
    fixture.RunFrame({MoveTo(200.0f, 150.0f), MouseDown(), Wheel(1.0f)});
    CHECK(fixture.play_input.down.Test(RIGHT));
    CHECK(fixture.play_input.right_button);
    CHECK_FALSE(fixture.play_input.down.Test(LEFT));
    CHECK_FALSE(fixture.play_input.pressed.Test(LEFT));
    CHECK(fixture.play_input.wheel_steps == 1.0f);
    fixture.RunFrame({MouseUp(MouseButton::Right)});
    CHECK(fixture.play_input.released.Test(RIGHT));
    fixture.RunFrame({Wheel(1.0f)});
    CHECK_FALSE(fixture.play_input.down.Test(LEFT));
    CHECK(fixture.play_input.wheel_steps == 0.0f);
}

TEST_CASE("ui pointer: wheel over ui is hidden")
{
    OneImageFixture fixture;
    SUBCASE("no button")
    {
        fixture.RunFrame({MoveTo(200.0f, 150.0f), Wheel(1.0f)});
        REQUIRE(fixture.play_input.readable);
        CHECK(fixture.play_input.wheel_steps == 0.0f);
        fixture.RunFrame({MoveTo(10.0f, 10.0f), Wheel(1.0f)});
        CHECK(fixture.play_input.wheel_steps == 1.0f);
    }
    SUBCASE("a button pressed outside is held")
    {
        fixture.RunFrame({MoveTo(10.0f, 10.0f), MouseDown(MouseButton::Right)});
        fixture.RunFrame({MoveTo(200.0f, 150.0f), Wheel(1.0f)});
        CHECK(fixture.play_input.ui_pointer.hit == fixture.image->GetGuid());
        CHECK(fixture.play_input.wheel_steps == 1.0f);
    }
}

TEST_CASE("ui pointer: wheel is kept before hiding")
{
    OneImageFixture fixture;
    const auto check_wheel = [&fixture](float ui, float script) {
        CHECK(fixture.play_input.ui_pointer.wheel_steps == ui);
        CHECK(fixture.play_input.wheel_steps == script);
    };
    fixture.RunFrame({MoveTo(200.0f, 150.0f), Wheel(-2.0f)});
    check_wheel(-2.0f, 0.0f);
    fixture.RunFrame();
    check_wheel(0.0f, 0.0f);
    fixture.RunFrame({Wheel(-2.0f)});
    fixture.RunFrame({MoveTo(10.0f, 10.0f), Wheel(-2.0f)});
    check_wheel(0.0f, -2.0f);

    fixture.RunFrame({MoveTo(200.0f, 150.0f), Wheel(-2.0f)});
    check_wheel(-2.0f, 0.0f);
    SUBCASE("focus lost")
    {
        fixture.RunFrame({Wheel(-2.0f), FocusEvent(false)});
        check_wheel(0.0f, 0.0f);
    }
    SUBCASE("paused")
    {
        fixture.controller.SetState(PlayState::Paused);
        fixture.RunFrame({Wheel(-2.0f)});
        check_wheel(0.0f, 0.0f);
    }
}

TEST_CASE("ui pointer: press and release in one frame")
{
    OneImageFixture fixture;
    fixture.RunFrame({MoveTo(200.0f, 150.0f)});
    fixture.RunFrame({MouseDown(), MouseUp()});
    REQUIRE(fixture.play_input.readable);
    CHECK_FALSE(fixture.IsLeftVisible());
    CHECK(fixture.play_input.ui_pointer.left_pressed);
    CHECK(fixture.play_input.ui_pointer.left_released);
    CHECK_FALSE(fixture.play_input.ui_pointer.captured.Test(LEFT));
    fixture.RunFrame({MoveTo(10.0f, 10.0f), MouseDown()});
    CHECK(fixture.play_input.pressed.Test(LEFT));
    CHECK(fixture.play_input.down.Test(LEFT));
}

TEST_CASE("ui pointer: stopped and paused do nothing")
{
    for (const PlayState state : {PlayState::Stopped, PlayState::Paused})
    {
        CAPTURE(static_cast<int>(state));
        OneImageFixture fixture;
        fixture.RunFrame({MoveTo(200.0f, 150.0f)});
        CHECK(fixture.play_input.ui_pointer.is_active);
        CHECK(fixture.play_input.ui_pointer.hit == fixture.image->GetGuid());
        fixture.controller.SetState(state);
        fixture.RunFrame({MouseDown()});
        CHECK_FALSE(fixture.play_input.ui_pointer.is_active);
        CHECK(fixture.play_input.ui_pointer.hit == Guid{});
        CHECK_FALSE(fixture.play_input.ui_pointer.left_down);
        for (const int32_t key : BUTTON_KEYS)
        {
            CHECK_FALSE(fixture.play_input.ui_pointer.captured.Test(key));
        }
    }
}

TEST_CASE("ui pointer: capture survives a pause")
{
    OneImageFixture fixture;
    fixture.RunFrame({MoveTo(200.0f, 150.0f), MouseDown()});
    fixture.controller.SetState(PlayState::Paused);
    fixture.RunFrame();
    CHECK(fixture.play_input.ui_pointer.captured.Test(LEFT));
    fixture.controller.SetState(PlayState::Playing);
    fixture.RunFrame();
    REQUIRE(fixture.play_input.readable);
    CHECK(fixture.play_input.ui_pointer.left_down);
    CHECK_FALSE(fixture.play_input.down.Test(LEFT));
}

TEST_CASE("ui pointer: losing focus drops the capture")
{
    OneImageFixture fixture;
    fixture.RunFrame({MoveTo(200.0f, 150.0f), MouseDown()});
    fixture.RunFrame({FocusEvent(false)});
    CHECK_FALSE(fixture.play_input.ui_pointer.captured.Test(LEFT));
    fixture.RunFrame({FocusEvent(true), MoveTo(10.0f, 10.0f), MouseDown()});
    REQUIRE(fixture.play_input.readable);
    CHECK(fixture.play_input.pressed.Test(LEFT));
}

TEST_CASE("ui pointer: losing focus while paused drops the capture")
{
    OneImageFixture fixture;
    fixture.RunFrame({MoveTo(200.0f, 150.0f), MouseDown()});
    fixture.controller.SetState(PlayState::Paused);
    fixture.RunFrame({FocusEvent(false)});
    CHECK_FALSE(fixture.play_input.ui_pointer.captured.Test(LEFT));
    fixture.controller.SetState(PlayState::Playing);
    fixture.RunFrame({FocusEvent(true), MoveTo(10.0f, 10.0f), MouseDown()});
    REQUIRE(fixture.play_input.readable);
    CHECK(fixture.play_input.down.Test(LEFT));
    CHECK(fixture.play_input.pressed.Test(LEFT));
}

TEST_CASE("ui pointer: steady frame does not allocate")
{
    for (const bool is_held : {true, false})
    {
        CAPTURE(is_held);
        OneImageFixture fixture;
        fixture.Inject({MoveTo(200.0f, 150.0f)});
        if (is_held)
        {
            fixture.Inject({MouseDown()});
        }
        for (int frame = 0; frame < 3; ++frame)
        {
            fixture.RunFrame();
        }
        REQUIRE(fixture.play_input.ui_pointer.captured.Test(LEFT) == is_held);
        const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
        fixture.RunFrame();
        CHECK(SDEngine::Tests::GetThreadAllocationCount() == before);
        CHECK(fixture.play_input.ui_pointer.hit == fixture.image->GetGuid());
    }
}

TEST_CASE("ui pointer: scripts run after the ui")
{
    const auto registered = SDEngine::Scene::SystemRegistry::Get().GetSystems();
    std::vector<SDEngine::Scene::SystemDesc> table(registered.begin(), registered.end());
    table.push_back(
        SDEngine::Tests::MakeDesc("AReader", FrameTiming::Initialization, {}, {.after = {"PlayInputSystem"}}));
    const auto schedule = SDEngine::Scene::BuildSchedule(table);
    REQUIRE(schedule.has_value());
    const std::vector<std::string> order = schedule->GetOrder(FrameTiming::Initialization);
    const auto input = std::ranges::find(order, "PlayInputSystem");
    const auto pointer = std::ranges::find(order, "UiPointerSystem");
    const auto reader = std::ranges::find(order, "AReader");
    REQUIRE(input != order.end());
    REQUIRE(pointer != order.end());
    REQUIRE(reader != order.end());
    CHECK(input < pointer);
    CHECK(pointer < reader);
}

TEST_CASE("ui pointer: conversions round trip")
{
    namespace Ui = SDEngine::Scene;
    Ui::UiLayoutResult layout;
    // 回転 30 度、拡大 2。
    DirectX::XMStoreFloat4x4(&layout.world, DirectX::XMMatrixScaling(2.0f, 2.0f, 1.0f) *
                                                DirectX::XMMatrixRotationZ(DirectX::XMConvertToRadians(30.0f)) *
                                                DirectX::XMMatrixTranslation(320.0f, 240.0f, 0.0f));
    layout.scale_factor = 1.5f;
    const Ui::UiScreenSize screen{1280, 720};
    const Ui::UiInputRect rect{100.0f, 50.0f, 640.0f, 360.0f};

    // 画面の px の (150, 420) は、半分の大きさの表示で (175, 260)。
    const SDEngine::Vector2 screen_point = Ui::CanvasToScreen({100.0f, 200.0f}, screen, layout.scale_factor);
    CHECK(std::abs(screen_point.x - 150.0f) <= 0.01f);
    CHECK(std::abs(screen_point.y - 420.0f) <= 0.01f);
    const SDEngine::Float2 shown = Ui::ScreenToInput(screen_point, rect, screen);
    CHECK(std::abs(shown.x - 175.0f) <= 0.01f);
    CHECK(std::abs(shown.y - 260.0f) <= 0.01f);
    // 表示の四角が無ければ、画面の px のまま。
    const SDEngine::Float2 raw = Ui::ScreenToInput(screen_point, Ui::UiInputRect{}, screen);
    CHECK(raw.x == screen_point.x);
    CHECK(raw.y == screen_point.y);

    const SDEngine::Vector2 local{12.0f, -7.0f};
    const SDEngine::Float2 input = Ui::ScreenToInput(
        Ui::CanvasToScreen(Ui::LocalToCanvas(layout, local), screen, layout.scale_factor), rect, screen);
    Ui::Scene scene;
    scene.SetUiScreenSize(screen);
    const std::optional<SDEngine::Vector2> back =
        Ui::ScreenToLocal(scene, layout, Ui::InputToScreen(input, rect, screen));
    REQUIRE(back.has_value());
    CHECK(std::abs(back->x - local.x) <= 0.01f);
    CHECK(std::abs(back->y - local.y) <= 0.01f);
}
