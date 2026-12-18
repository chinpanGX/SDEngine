#include "pch.h"
#include "Scene/Input.h"

#include <initializer_list>

#include "Scene/InputAxisState.h"
#include "Scene/PlayInput.h"

namespace SDEngine::Scene
{
    namespace
    {
        [[nodiscard]] InputButton FromKeyCode(KeyCode key) noexcept
        {
            const int32_t joystick_button = ToJoystickButton(key);
            if (joystick_button >= 0)
            {
                return {.kind = InputButton::Kind::Joystick, .code = joystick_button};
            }
            return {.kind = InputButton::Kind::Key, .code = ToVirtualKey(key)};
        }

        [[nodiscard]] InputButton FromMouseButton(int32_t button) noexcept
        {
            switch (button)
            {
            case 0:
                return FromKeyCode(KeyCode::Mouse0);
            case 1:
                return FromKeyCode(KeyCode::Mouse1);
            case 2:
                return FromKeyCode(KeyCode::Mouse2);
            default:
                return {};
            }
        }

        // 軸の正のボタンのどれかが phase なら真。
        [[nodiscard]] bool TestAxisButton(const PlayInput& input, std::string_view axis_name,
                                          ButtonPhase phase) noexcept
        {
            for (const Asset::InputAxis& axis : input.axis_settings.axes)
            {
                if (axis.name != axis_name)
                {
                    continue;
                }
                for (const std::string_view name :
                     {std::string_view(axis.positive_button), std::string_view(axis.alt_positive_button)})
                {
                    InputButton button = ParseInputButton(name);
                    if (button.kind == InputButton::Kind::Joystick && button.pad < 0 && axis.joy_num > 0)
                    {
                        button.pad = axis.joy_num - 1;
                    }
                    if (TestInputButton(input, button, phase))
                    {
                        return true;
                    }
                }
            }
            return false;
        }
    }

    bool Input::IsReadable() const noexcept
    {
        return this->play_input != nullptr && this->play_input->readable;
    }

    float Input::GetAxis(std::string_view axis_name) const noexcept
    {
        return this->IsReadable() ? this->play_input->axis_state.GetValue(*this->play_input, axis_name) : 0.0f;
    }

    float Input::GetAxisRaw(std::string_view axis_name) const noexcept
    {
        return this->IsReadable() ? this->play_input->axis_state.GetRawValue(*this->play_input, axis_name) : 0.0f;
    }

    bool Input::GetButton(std::string_view axis_name) const noexcept
    {
        return this->IsReadable() && TestAxisButton(*this->play_input, axis_name, ButtonPhase::Held);
    }

    bool Input::GetButtonDown(std::string_view axis_name) const noexcept
    {
        return this->IsReadable() && TestAxisButton(*this->play_input, axis_name, ButtonPhase::Pressed);
    }

    bool Input::GetButtonUp(std::string_view axis_name) const noexcept
    {
        return this->IsReadable() && TestAxisButton(*this->play_input, axis_name, ButtonPhase::Released);
    }

    bool Input::GetKey(KeyCode key) const noexcept
    {
        return this->IsReadable() && TestInputButton(*this->play_input, FromKeyCode(key), ButtonPhase::Held);
    }

    bool Input::GetKeyDown(KeyCode key) const noexcept
    {
        return this->IsReadable() && TestInputButton(*this->play_input, FromKeyCode(key), ButtonPhase::Pressed);
    }

    bool Input::GetKeyUp(KeyCode key) const noexcept
    {
        return this->IsReadable() && TestInputButton(*this->play_input, FromKeyCode(key), ButtonPhase::Released);
    }

    bool Input::GetMouseButton(int32_t button) const noexcept
    {
        return this->IsReadable() && TestInputButton(*this->play_input, FromMouseButton(button), ButtonPhase::Held);
    }

    bool Input::GetMouseButtonDown(int32_t button) const noexcept
    {
        return this->IsReadable() && TestInputButton(*this->play_input, FromMouseButton(button), ButtonPhase::Pressed);
    }

    bool Input::GetMouseButtonUp(int32_t button) const noexcept
    {
        return this->IsReadable() && TestInputButton(*this->play_input, FromMouseButton(button), ButtonPhase::Released);
    }

    Float2 Input::GetMousePosition() const noexcept
    {
        return this->IsReadable() ? this->play_input->mouse_position : Float2{};
    }

    Int2 Input::GetMouseDelta() const noexcept
    {
        return this->IsReadable() ? this->play_input->mouse_delta : Int2{};
    }

    float Input::GetMouseScrollDelta() const noexcept
    {
        return this->IsReadable() ? this->play_input->wheel_steps : 0.0f;
    }
}
