#include <array>
#include <optional>
#include <utility>

#include <doctest/doctest.h>

#include "Core/TaskScheduler.h"
#include "Scene/GamepadPoller.h"
#include "Scene/Input.h"
#include "Scene/KeyCode.h"
#include "Scene/PlayController.h"
#include "Scene/PlayInput.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"

// ゲームパッドの番号の対応。XInput の値を変換し、PlayInputSystem を回して Input から読む。
namespace
{
    using SDEngine::InputEvent;
    using SDEngine::InputEventType;
    using SDEngine::Asset::InputAxis;
    using SDEngine::Asset::InputAxisType;
    using SDEngine::Scene::GamepadState;
    using SDEngine::Scene::Input;
    using SDEngine::Scene::KeyCode;
    using SDEngine::Scene::PlayState;
    using SDEngine::Scene::ToGamepadState;

    constexpr float FRAME_SECONDS = 0.125f;

    InputEvent FocusEvent(bool focused)
    {
        return {.type = focused ? InputEventType::FocusGained : InputEventType::FocusLost};
    }

    struct GamepadFixture
    {
        GamepadFixture()
        {
            const auto desc = SDEngine::Scene::SystemRegistry::Get().Find("PlayInputSystem");
            REQUIRE(desc.has_value());
            const std::array<SDEngine::Scene::SystemDesc, 1> table = {desc->get()};
            const auto schedule = SDEngine::Scene::BuildSchedule(table);
            REQUIRE(schedule.has_value());
            this->runner.emplace(*schedule);
            this->controller.SetState(PlayState::Playing);
            // 軸 0〜5 を、すべてのゲームパッドから読む軸として並べる。
            for (int32_t axis = 0; axis < 6; ++axis)
            {
                this->play_input.axis_settings.axes.push_back({.name = AXIS_NAMES[static_cast<size_t>(axis)],
                                                               .sensitivity = 1.0f,
                                                               .type = InputAxisType::JoystickAxis,
                                                               .axis = axis});
            }
        }

        void SetFocus(bool focused)
        {
            const std::array<InputEvent, 1> events = {FocusEvent(focused)};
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

        static constexpr std::array<const char*, 6> AXIS_NAMES = {"Axis0", "Axis1", "Axis2", "Axis3", "Axis4", "Axis5"};

        SDEngine::TaskScheduler scheduler;
        std::optional<SDEngine::Scene::SystemRunner> runner;
        SDEngine::Scene::Scene scene;
        SDEngine::Scene::PlayController controller;
        SDEngine::Scene::PlayInput play_input;
    };

    [[nodiscard]] KeyCode JoystickButton(int32_t index)
    {
        return static_cast<KeyCode>(static_cast<int32_t>(KeyCode::JoystickButton0) + index);
    }
}

TEST_SUITE("Gamepad")
{
    // ボタンの番号は wButtons のビットの位置（10 と 11 は使わない）
    TEST_CASE("Gamepad button numbers follow the XInput bit positions")
    {
        const std::array<std::pair<int32_t, WORD>, 14> table = {{
            {0, XINPUT_GAMEPAD_DPAD_UP},
            {1, XINPUT_GAMEPAD_DPAD_DOWN},
            {2, XINPUT_GAMEPAD_DPAD_LEFT},
            {3, XINPUT_GAMEPAD_DPAD_RIGHT},
            {4, XINPUT_GAMEPAD_START},
            {5, XINPUT_GAMEPAD_BACK},
            {6, XINPUT_GAMEPAD_LEFT_THUMB},
            {7, XINPUT_GAMEPAD_RIGHT_THUMB},
            {8, XINPUT_GAMEPAD_LEFT_SHOULDER},
            {9, XINPUT_GAMEPAD_RIGHT_SHOULDER},
            {12, XINPUT_GAMEPAD_A},
            {13, XINPUT_GAMEPAD_B},
            {14, XINPUT_GAMEPAD_X},
            {15, XINPUT_GAMEPAD_Y},
        }};
        for (const auto& [index, bit] : table)
        {
            CAPTURE(index);
            GamepadFixture fixture;
            fixture.SetFocus(true);
            XINPUT_GAMEPAD pad{};
            pad.wButtons = bit;
            fixture.play_input.gamepads[1] = ToGamepadState(pad);
            fixture.RunFrame();
            const Input input = fixture.GetInput();
            for (int32_t other = 0; other < 16; ++other)
            {
                CAPTURE(other);
                CHECK(input.GetKey(JoystickButton(other)) == (other == index));
            }
            CHECK(input.GetKeyDown(JoystickButton(index)));
        }
    }

    // 軸の番号は XINPUT_GAMEPAD の項目の並び。トリガーは 0〜1、スティックは -1〜1（上と右が正）
    TEST_CASE("Gamepad axis numbers follow the XInput field order")
    {
        XINPUT_GAMEPAD pad{};
        pad.bLeftTrigger = 255;
        pad.bRightTrigger = 51;
        pad.sThumbLX = 32767;
        pad.sThumbLY = -32768;
        pad.sThumbRX = -32767;
        pad.sThumbRY = 0;
        const GamepadState state = ToGamepadState(pad);
        CHECK(state.axes[0] == 1.0f);
        CHECK(state.axes[1] == doctest::Approx(0.2f));
        CHECK(state.axes[2] == 1.0f);
        CHECK(state.axes[3] == -1.0f);
        CHECK(state.axes[4] == -1.0f);
        CHECK(state.axes[5] == 0.0f);

        GamepadFixture fixture;
        fixture.SetFocus(true);
        fixture.play_input.gamepads[3] = state;
        fixture.RunFrame();
        const Input input = fixture.GetInput();
        CHECK(input.GetAxisRaw("Axis0") == 1.0f);
        CHECK(input.GetAxisRaw("Axis1") == doctest::Approx(0.2f));
        CHECK(input.GetAxisRaw("Axis2") == 1.0f);
        CHECK(input.GetAxisRaw("Axis3") == -1.0f);
        CHECK(input.GetAxisRaw("Axis4") == -1.0f);
        CHECK(input.GetAxisRaw("Axis5") == 0.0f);
    }

    // Game View にフォーカスが無いと、軸は 0、ボタンは偽
    TEST_CASE("Gamepad reads nothing without focus")
    {
        GamepadFixture fixture;
        fixture.SetFocus(false);
        fixture.play_input.gamepads[0] = {.buttons = XINPUT_GAMEPAD_A, .axes = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f}};
        fixture.RunFrame();
        const Input input = fixture.GetInput();
        CHECK_FALSE(input.GetKey(KeyCode::JoystickButton12));
        CHECK_FALSE(input.GetKeyDown(KeyCode::JoystickButton12));
        for (const char* name : GamepadFixture::AXIS_NAMES)
        {
            CAPTURE(name);
            CHECK(input.GetAxisRaw(name) == 0.0f);
        }
    }

    // 未接続のゲームパッド（空の状態）は、軸が 0、ボタンが偽
    TEST_CASE("Gamepad disconnected pads read as zero")
    {
        GamepadFixture fixture;
        fixture.SetFocus(true);
        fixture.RunFrame();
        const Input input = fixture.GetInput();
        for (int32_t index = 0; index < 16; ++index)
        {
            CHECK_FALSE(input.GetKey(JoystickButton(index)));
        }
        for (const char* name : GamepadFixture::AXIS_NAMES)
        {
            CHECK(input.GetAxisRaw(name) == 0.0f);
        }
    }
}
