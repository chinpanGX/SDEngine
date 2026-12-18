#include <array>
#include <initializer_list>
#include <optional>
#include <utility>

#include <doctest/doctest.h>

#include "Core/TaskScheduler.h"
#include "Scene/Input.h"
#include "Scene/KeyCode.h"
#include "Scene/PlayController.h"
#include "Scene/PlayInput.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"

// スクリプトから使う入力の機能（Unity の Input に当たる）。入力を注入し、PlayInputSystem を 1 フレームずつ回す。
namespace
{
    using SDEngine::InputEvent;
    using SDEngine::InputEventType;
    using SDEngine::MouseButton;
    using SDEngine::Asset::InputAxis;
    using SDEngine::Asset::InputAxisType;
    using SDEngine::Scene::Input;
    using SDEngine::Scene::KeyCode;
    using SDEngine::Scene::PlayState;

    // 2 進で割り切れる経過時間にして、毎フレームの増え方を誤差なしで比べる。
    constexpr float FRAME_SECONDS = 0.125f;

    constexpr int32_t VK_RIGHT_ARROW = 0x27;
    constexpr int32_t VK_LEFT_ARROW = 0x25;

    InputEvent FocusEvent(bool focused)
    {
        return {.type = focused ? InputEventType::FocusGained : InputEventType::FocusLost};
    }

    InputEvent KeyDown(int32_t key)
    {
        return {.type = InputEventType::KeyDown, .key = key};
    }

    InputEvent KeyUp(int32_t key)
    {
        return {.type = InputEventType::KeyUp, .key = key};
    }

    InputEvent MouseDown(MouseButton button)
    {
        return {.type = InputEventType::MouseDown, .button = button};
    }

    InputEvent MouseUp(MouseButton button)
    {
        return {.type = InputEventType::MouseUp, .button = button};
    }

    InputEvent MouseMoveTo(float x, float y)
    {
        return {.type = InputEventType::MouseMove, .x = x, .y = y};
    }

    InputEvent Wheel(float steps)
    {
        return {.type = InputEventType::MouseWheel, .wheel = steps};
    }

    struct InputFixture
    {
        explicit InputFixture(PlayState state)
        {
            const auto desc = SDEngine::Scene::SystemRegistry::Get().Find("PlayInputSystem");
            REQUIRE(desc.has_value());
            const std::array<SDEngine::Scene::SystemDesc, 1> table = {desc->get()};
            const auto schedule = SDEngine::Scene::BuildSchedule(table);
            REQUIRE(schedule.has_value());
            this->runner.emplace(*schedule);
            this->controller.SetState(state);
        }

        void Inject(std::initializer_list<InputEvent> events)
        {
            this->play_input.collector.Collect(events);
        }

        void RunFrame()
        {
            this->scheduler.BeginFrame();
            this->play_input.play_state = this->controller.GetState();
            this->runner->Run(this->scene, this->controller.BeginFrame(), FRAME_SECONDS, &this->play_input);
        }

        [[nodiscard]] Input GetInput() const
        {
            return Input(&this->play_input);
        }

        SDEngine::TaskScheduler scheduler;
        std::optional<SDEngine::Scene::SystemRunner> runner;
        SDEngine::Scene::Scene scene;
        SDEngine::Scene::PlayController controller;
        SDEngine::Scene::PlayInput play_input;
    };

    InputAxis KeyAxis(const char* name, const char* negative, const char* positive, bool snap)
    {
        return {.name = name,
                .negative_button = negative,
                .positive_button = positive,
                .gravity = 3.0f,
                .dead = 0.001f,
                .sensitivity = 3.0f,
                .snap = snap};
    }
}

TEST_SUITE("Input")
{
    // 1. 押し続けると sensitivity × 経過時間ずつ増えて 1 で止まり、離すと gravity × 経過時間ずつ減って 0 で止まる
    TEST_CASE("axis moves toward the target by sensitivity and returns by gravity")
    {
        InputFixture fixture(PlayState::Playing);
        fixture.Inject({FocusEvent(true), KeyDown(VK_RIGHT_ARROW)});
        // 既定の Horizontal は、sensitivity も gravity も 3。
        for (const float expected : {0.375f, 0.75f, 1.0f, 1.0f})
        {
            fixture.RunFrame();
            CHECK(fixture.GetInput().GetAxis("Horizontal") == expected);
            CHECK(fixture.GetInput().GetAxisRaw("Horizontal") == 1.0f);
        }
        fixture.Inject({KeyUp(VK_RIGHT_ARROW)});
        for (const float expected : {0.625f, 0.25f, 0.0f, 0.0f})
        {
            fixture.RunFrame();
            CHECK(fixture.GetInput().GetAxis("Horizontal") == expected);
            CHECK(fixture.GetInput().GetAxisRaw("Horizontal") == 0.0f);
        }
    }

    // 2. snap が真なら、正を押している間に負を押すと 0 から負へ動く
    TEST_CASE("snap axis restarts from zero when the opposite button is pressed")
    {
        for (const bool snap : {true, false})
        {
            CAPTURE(snap);
            InputFixture fixture(PlayState::Playing);
            fixture.play_input.axis_settings.axes = {KeyAxis("Move", "left", "right", snap)};
            fixture.Inject({FocusEvent(true), KeyDown(VK_RIGHT_ARROW)});
            fixture.RunFrame();
            fixture.RunFrame();
            CHECK(fixture.GetInput().GetAxis("Move") == 0.75f);
            fixture.Inject({KeyDown(VK_LEFT_ARROW)});
            fixture.RunFrame();
            CHECK(fixture.GetInput().GetAxis("Move") == (snap ? -0.375f : 0.375f));
            CHECK(fixture.GetInput().GetAxisRaw("Move") == -1.0f);
        }
    }

    // 3. ゲームパッドの軸は、絶対値が dead より小さいと 0。invert が真なら符号が逆
    TEST_CASE("gamepad axis applies dead zone and invert")
    {
        InputFixture fixture(PlayState::Playing);
        fixture.play_input.axis_settings.axes = {
            {.name = "Stick", .dead = 0.2f, .sensitivity = 1.0f, .type = InputAxisType::JoystickAxis, .axis = 2},
            {.name = "Inverted",
             .dead = 0.2f,
             .sensitivity = 1.0f,
             .invert = true,
             .type = InputAxisType::JoystickAxis,
             .axis = 2}};
        fixture.Inject({FocusEvent(true)});
        fixture.play_input.gamepads[0].axes[2] = 0.1f;
        fixture.RunFrame();
        CHECK(fixture.GetInput().GetAxis("Stick") == 0.0f);
        CHECK(fixture.GetInput().GetAxisRaw("Inverted") == 0.0f);

        fixture.play_input.gamepads[0].axes[2] = 0.5f;
        fixture.RunFrame();
        CHECK(fixture.GetInput().GetAxis("Stick") == 0.5f);
        CHECK(fixture.GetInput().GetAxis("Inverted") == -0.5f);
        CHECK(fixture.GetInput().GetAxisRaw("Inverted") == -0.5f);
    }

    // joyNum が 0 の軸はすべてのゲームパッド、1〜4 は XInput の 0〜3 番だけを読む
    TEST_CASE("gamepad axis reads the gamepad chosen by joyNum")
    {
        InputFixture fixture(PlayState::Playing);
        fixture.play_input.axis_settings.axes = {
            {.name = "Any", .sensitivity = 1.0f, .type = InputAxisType::JoystickAxis, .axis = 3},
            {.name = "Second", .sensitivity = 1.0f, .type = InputAxisType::JoystickAxis, .axis = 3, .joy_num = 2}};
        fixture.Inject({FocusEvent(true)});
        fixture.play_input.gamepads[2].axes[3] = -0.75f;
        fixture.RunFrame();
        CHECK(fixture.GetInput().GetAxis("Any") == -0.75f);
        CHECK(fixture.GetInput().GetAxis("Second") == 0.0f);
    }

    // 4. Mouse X は、移動量 × 0.1。Mouse Y は上が正、ホイールは 1 目盛りが 0.1
    TEST_CASE("mouse axes scale the movement by sensitivity")
    {
        InputFixture fixture(PlayState::Playing);
        fixture.Inject({FocusEvent(true), MouseMoveTo(100, 100), MouseMoveTo(110, 96), Wheel(+2)});
        fixture.RunFrame();
        const Input input = fixture.GetInput();
        CHECK(input.GetAxis("Mouse X") == doctest::Approx(1.0f));
        CHECK(input.GetAxisRaw("Mouse X") == doctest::Approx(1.0f));
        CHECK(input.GetAxis("Mouse Y") == doctest::Approx(0.4f));
        CHECK(input.GetAxis("Mouse ScrollWheel") == doctest::Approx(0.2f));
        CHECK(input.GetMouseDelta() == SDEngine::Int2{10, -4});
        CHECK(input.GetMousePosition() == SDEngine::Float2{110.0f, 96.0f});
        CHECK(input.GetMouseScrollDelta() == 2.0f);

        fixture.RunFrame();
        CHECK(fixture.GetInput().GetAxis("Mouse X") == 0.0f);
    }

    // 5. GetKeyDown は押したフレームだけ真。GetKeyUp は離したフレームだけ真
    TEST_CASE("key down and up are true only in that frame")
    {
        InputFixture fixture(PlayState::Playing);
        fixture.Inject({FocusEvent(true), KeyDown('A')});
        fixture.RunFrame();
        CHECK(fixture.GetInput().GetKeyDown(KeyCode::A));
        CHECK(fixture.GetInput().GetKey(KeyCode::A));
        CHECK_FALSE(fixture.GetInput().GetKeyUp(KeyCode::A));
        CHECK_FALSE(fixture.GetInput().GetKeyDown(KeyCode::B));

        fixture.RunFrame();
        CHECK_FALSE(fixture.GetInput().GetKeyDown(KeyCode::A));
        CHECK(fixture.GetInput().GetKey(KeyCode::A));

        fixture.Inject({KeyUp('A')});
        fixture.RunFrame();
        CHECK(fixture.GetInput().GetKeyUp(KeyCode::A));
        CHECK_FALSE(fixture.GetInput().GetKey(KeyCode::A));

        fixture.RunFrame();
        CHECK_FALSE(fixture.GetInput().GetKeyUp(KeyCode::A));
    }

    TEST_CASE("key codes map to Windows virtual keys")
    {
        InputFixture fixture(PlayState::Playing);
        fixture.Inject({FocusEvent(true), KeyDown('7'), KeyDown(0x63), KeyDown(0x71), KeyDown(0x10), KeyDown(0x0D)});
        fixture.RunFrame();
        const Input input = fixture.GetInput();
        CHECK(input.GetKey(KeyCode::Alpha7));
        CHECK(input.GetKey(KeyCode::Keypad3));
        CHECK(input.GetKey(KeyCode::F2));
        CHECK(input.GetKey(KeyCode::LeftShift));
        CHECK(input.GetKey(KeyCode::Return));
        CHECK_FALSE(input.GetKey(KeyCode::Alpha3));
    }

    TEST_CASE("mouse buttons are read by number and by key code")
    {
        InputFixture fixture(PlayState::Playing);
        fixture.Inject({FocusEvent(true), MouseDown(MouseButton::Left), MouseDown(MouseButton::Middle)});
        fixture.RunFrame();
        CHECK(fixture.GetInput().GetMouseButtonDown(0));
        CHECK(fixture.GetInput().GetMouseButton(2));
        CHECK_FALSE(fixture.GetInput().GetMouseButton(1));
        CHECK(fixture.GetInput().GetKey(KeyCode::Mouse0));
        // 既定の Fire1 は、代わりの正のボタンが mouse 0。
        CHECK(fixture.GetInput().GetButtonDown("Fire1"));

        fixture.Inject({MouseUp(MouseButton::Left)});
        fixture.RunFrame();
        CHECK(fixture.GetInput().GetMouseButtonUp(0));
        CHECK(fixture.GetInput().GetButtonUp("Fire1"));
        CHECK_FALSE(fixture.GetInput().GetMouseButton(0));
        CHECK(fixture.GetInput().GetMouseButton(2));
    }

    TEST_CASE("buttons read keys and gamepad buttons by axis name")
    {
        InputFixture fixture(PlayState::Playing);
        fixture.Inject({FocusEvent(true)});
        // 既定の Jump は、space と joystick button 15。
        fixture.play_input.gamepads[1].buttons = 1u << 15;
        fixture.RunFrame();
        CHECK(fixture.GetInput().GetButtonDown("Jump"));
        CHECK(fixture.GetInput().GetButton("Jump"));
        CHECK(fixture.GetInput().GetKeyDown(KeyCode::JoystickButton15));

        fixture.RunFrame();
        CHECK_FALSE(fixture.GetInput().GetButtonDown("Jump"));
        CHECK(fixture.GetInput().GetButton("Jump"));

        fixture.play_input.gamepads[1].buttons = 0;
        fixture.RunFrame();
        CHECK(fixture.GetInput().GetButtonUp("Jump"));
        CHECK_FALSE(fixture.GetInput().GetButton("Jump"));
    }

    // 同じ名前の軸が複数あるときは、絶対値の最も大きい値
    TEST_CASE("axes with the same name return the largest magnitude")
    {
        InputFixture fixture(PlayState::Playing);
        fixture.Inject({FocusEvent(true)});
        // 既定の Horizontal は、キーの軸とゲームパッドの軸（左スティックの左右）の 2 つ。
        fixture.play_input.gamepads[0].axes[2] = -0.5f;
        fixture.RunFrame();
        CHECK(fixture.GetInput().GetAxis("Horizontal") == -0.5f);

        fixture.Inject({KeyDown(VK_RIGHT_ARROW)});
        fixture.RunFrame();
        fixture.RunFrame();
        CHECK(fixture.GetInput().GetAxis("Horizontal") == 0.75f);
        CHECK(fixture.GetInput().GetAxis("Unknown") == 0.0f);
    }

    // 6. 停止中、一時停止中、フォーカスが無いときは、どの関数も 0 か偽
    TEST_CASE("input reads nothing while stopped, paused, or without focus")
    {
        for (const auto [state, focus] : {std::pair{PlayState::Stopped, true}, std::pair{PlayState::Paused, true},
                                          std::pair{PlayState::Playing, false}})
        {
            CAPTURE(static_cast<int>(state));
            InputFixture fixture(state);
            fixture.Inject({FocusEvent(focus), KeyDown(VK_RIGHT_ARROW), KeyDown('A'), KeyDown(0x20),
                            MouseDown(MouseButton::Left), MouseMoveTo(0, 0), MouseMoveTo(10, 10), Wheel(+1)});
            fixture.play_input.gamepads[0].axes[2] = 1.0f;
            fixture.play_input.gamepads[0].buttons = 1u << 15;
            fixture.RunFrame();
            fixture.Inject({KeyUp('A')});
            fixture.RunFrame();
            const Input input = fixture.GetInput();
            for (const char* name : {"Horizontal", "Mouse X", "Mouse Y", "Mouse ScrollWheel", "Jump"})
            {
                CAPTURE(name);
                CHECK(input.GetAxis(name) == 0.0f);
                CHECK(input.GetAxisRaw(name) == 0.0f);
                CHECK_FALSE(input.GetButton(name));
                CHECK_FALSE(input.GetButtonDown(name));
                CHECK_FALSE(input.GetButtonUp(name));
            }
            CHECK_FALSE(input.GetKey(KeyCode::RightArrow));
            CHECK_FALSE(input.GetKeyDown(KeyCode::Space));
            CHECK_FALSE(input.GetKeyUp(KeyCode::A));
            CHECK_FALSE(input.GetKey(KeyCode::JoystickButton15));
            CHECK_FALSE(input.GetMouseButton(0));
            CHECK_FALSE(input.GetMouseButtonDown(0));
            CHECK_FALSE(input.GetMouseButtonUp(0));
            CHECK(input.GetMouseDelta() == SDEngine::Int2{0, 0});
            CHECK(input.GetMousePosition() == SDEngine::Float2{0.0f, 0.0f});
            CHECK(input.GetMouseScrollDelta() == 0.0f);
        }
    }

    // play_input が無い実行（テスト、入力の無い実行）でも呼べる
    TEST_CASE("input without play input reads nothing")
    {
        const Input input(nullptr);
        CHECK(input.GetAxis("Horizontal") == 0.0f);
        CHECK_FALSE(input.GetKey(KeyCode::A));
        CHECK_FALSE(input.GetMouseButton(0));
    }
}
