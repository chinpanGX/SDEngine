#include "pch.h"
#include "Scene/InputAxisState.h"

#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <utility>

#include "Scene/KeyCode.h"
#include "Scene/PlayInput.h"

namespace SDEngine::Scene
{
    namespace
    {
        using Asset::InputAxis;
        using Asset::InputAxisType;

        // Unity のボタンの名前のうち、1 文字と番号付きの形（a、0、[0]、f1）以外のもの。値は仮想キーコード。
        // "enter" は Unity ではテンキーの Enter だが、ウィンドウは Return と区別せずに届けるので同じキーにする。
        constexpr std::array<std::pair<std::string_view, int32_t>, 25> NAMED_KEYS = {{
            {"backspace", 0x08}, {"tab", 0x09},        {"return", 0x0D},      {"enter", 0x0D},     {"escape", 0x1B},
            {"space", 0x20},     {"page up", 0x21},    {"page down", 0x22},   {"end", 0x23},       {"home", 0x24},
            {"left", 0x25},      {"up", 0x26},         {"right", 0x27},       {"down", 0x28},      {"insert", 0x2D},
            {"delete", 0x2E},    {"left shift", 0x10}, {"right shift", 0x10}, {"left ctrl", 0x11}, {"right ctrl", 0x11},
            {"left alt", 0x12},  {"right alt", 0x12},  {"mouse 0", 0x01},     {"mouse 1", 0x02},   {"mouse 2", 0x04},
        }};

        constexpr std::string_view JOYSTICK_PREFIX = "joystick ";
        constexpr std::string_view BUTTON_PREFIX = "button ";

        // 文字列の全体が 10 進の整数なら、その値。
        [[nodiscard]] bool ParseInt(std::string_view text, int32_t& value) noexcept
        {
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
            return error == std::errc{} && end == text.data() + text.size() && !text.empty();
        }

        [[nodiscard]] InputButton ParseJoystickButton(std::string_view rest) noexcept
        {
            // rest は "button N" か "M button N"（M は Unity のゲームパッドの番号。1〜4）。
            int32_t pad = -1;
            if (!rest.starts_with(BUTTON_PREFIX))
            {
                const size_t space = rest.find(' ');
                int32_t number = 0;
                if (space == std::string_view::npos || !ParseInt(rest.substr(0, space), number) || number < 1 ||
                    number > static_cast<int32_t>(GAMEPAD_COUNT))
                {
                    return {};
                }
                pad = number - 1;
                rest.remove_prefix(space + 1);
                if (!rest.starts_with(BUTTON_PREFIX))
                {
                    return {};
                }
            }
            rest.remove_prefix(BUTTON_PREFIX.size());
            int32_t index = 0;
            if (!ParseInt(rest, index) || index < 0 || index >= JOYSTICK_BUTTON_COUNT)
            {
                return {};
            }
            return {.kind = InputButton::Kind::Joystick, .code = index, .pad = pad};
        }

        [[nodiscard]] InputButton KeyButton(int32_t virtual_key) noexcept
        {
            return {.kind = InputButton::Kind::Key, .code = virtual_key};
        }

        [[nodiscard]] float MoveTowards(float current, float target, float max_delta) noexcept
        {
            if (std::abs(target - current) <= max_delta)
            {
                return target;
            }
            return current + (target > current ? max_delta : -max_delta);
        }

        [[nodiscard]] bool IsButtonHeld(const PlayInput& input, std::string_view name, int32_t joy_num) noexcept
        {
            InputButton button = ParseInputButton(name);
            if (button.kind == InputButton::Kind::Joystick && button.pad < 0 && joy_num > 0)
            {
                button.pad = joy_num - 1;
            }
            return TestInputButton(input, button, ButtonPhase::Held);
        }

        [[nodiscard]] bool IsButtonPressed(const PlayInput& input, std::string_view name, int32_t joy_num) noexcept
        {
            InputButton button = ParseInputButton(name);
            if (button.kind == InputButton::Kind::Joystick && button.pad < 0 && joy_num > 0)
            {
                button.pad = joy_num - 1;
            }
            return TestInputButton(input, button, ButtonPhase::Pressed);
        }

        // 正と負の両方を押しているときは、あとから押した向き。
        [[nodiscard]] float KeyTarget(const PlayInput& input, const InputAxis& axis, int8_t latest_direction) noexcept
        {
            const bool positive = IsButtonHeld(input, axis.positive_button, axis.joy_num) ||
                                  IsButtonHeld(input, axis.alt_positive_button, axis.joy_num);
            const bool negative = IsButtonHeld(input, axis.negative_button, axis.joy_num) ||
                                  IsButtonHeld(input, axis.alt_negative_button, axis.joy_num);
            if (positive && negative)
            {
                return static_cast<float>(latest_direction);
            }
            return positive ? 1.0f : (negative ? -1.0f : 0.0f);
        }

        [[nodiscard]] float MouseValue(const PlayInput& input, int32_t axis) noexcept
        {
            switch (axis)
            {
            case 0:
                return static_cast<float>(input.mouse_delta.x);
            case 1:
                // 画面の座標は下が正だが、Unity の Mouse Y は上が正。
                return -static_cast<float>(input.mouse_delta.y);
            case 2:
                return input.wheel_steps;
            default:
                return 0.0f;
            }
        }

        // joy_num が 0 なら、すべてのゲームパッドのうち絶対値の最も大きい値。
        [[nodiscard]] float JoystickValue(const PlayInput& input, int32_t axis, int32_t joy_num) noexcept
        {
            if (axis < 0 || axis >= static_cast<int32_t>(GAMEPAD_AXIS_COUNT))
            {
                return 0.0f;
            }
            float result = 0.0f;
            for (size_t pad = 0; pad < GAMEPAD_COUNT; ++pad)
            {
                if (joy_num > 0 && static_cast<int32_t>(pad) != joy_num - 1)
                {
                    continue;
                }
                const float value = input.gamepads[pad].axes[static_cast<size_t>(axis)];
                if (std::abs(value) > std::abs(result))
                {
                    result = value;
                }
            }
            return result;
        }

        [[nodiscard]] float Filter(const InputAxis& axis, float value) noexcept
        {
            const float signed_value = axis.invert ? -value : value;
            return std::abs(signed_value) < axis.dead ? 0.0f : signed_value;
        }

        [[nodiscard]] float LargerMagnitude(float a, float b) noexcept
        {
            return std::abs(b) > std::abs(a) ? b : a;
        }
    }

    InputButton ParseInputButton(std::string_view name) noexcept
    {
        if (name.size() == 1)
        {
            const char c = name[0];
            if (c >= 'a' && c <= 'z')
            {
                return KeyButton('A' + (c - 'a'));
            }
            if (c >= '0' && c <= '9')
            {
                return KeyButton(c);
            }
        }
        if (name.size() == 3 && name[0] == '[' && name[2] == ']' && name[1] >= '0' && name[1] <= '9')
        {
            return KeyButton(static_cast<int32_t>(KeyCode::Keypad0) + (name[1] - '0'));
        }
        int32_t function_number = 0;
        if (name.size() >= 2 && name[0] == 'f' && ParseInt(name.substr(1), function_number) && function_number >= 1 &&
            function_number <= 12)
        {
            return KeyButton(static_cast<int32_t>(KeyCode::F1) + function_number - 1);
        }
        if (name.starts_with(JOYSTICK_PREFIX))
        {
            return ParseJoystickButton(name.substr(JOYSTICK_PREFIX.size()));
        }
        for (const auto& [key_name, virtual_key] : NAMED_KEYS)
        {
            if (key_name == name)
            {
                return KeyButton(virtual_key);
            }
        }
        return {};
    }

    bool TestInputButton(const PlayInput& input, InputButton button, ButtonPhase phase) noexcept
    {
        if (!input.readable)
        {
            return false;
        }
        switch (button.kind)
        {
        case InputButton::Kind::Key:
            switch (phase)
            {
            case ButtonPhase::Held:
                return input.down.Test(button.code);
            case ButtonPhase::Pressed:
                return input.pressed.Test(button.code);
            case ButtonPhase::Released:
                return input.released.Test(button.code);
            }
            return false;
        case InputButton::Kind::Joystick:
            for (size_t pad = 0; pad < GAMEPAD_COUNT; ++pad)
            {
                if (button.pad >= 0 && static_cast<int32_t>(pad) != button.pad)
                {
                    continue;
                }
                const uint16_t bits = phase == ButtonPhase::Held      ? input.gamepads[pad].buttons
                                      : phase == ButtonPhase::Pressed ? input.gamepad_pressed[pad]
                                                                      : input.gamepad_released[pad];
                if ((bits & (1u << button.code)) != 0)
                {
                    return true;
                }
            }
            return false;
        case InputButton::Kind::None:
            break;
        }
        return false;
    }

    void InputAxisState::Update(const PlayInput& input, float delta_seconds)
    {
        this->entries.resize(input.axis_settings.axes.size());
        for (Entry& entry : this->entries)
        {
            entry.previous_value = entry.value;
            entry.previous_direction = entry.latest_direction;
        }
        this->Advance(input, delta_seconds);
    }

    void InputAxisState::Reapply(const PlayInput& input, float delta_seconds)
    {
        this->entries.resize(input.axis_settings.axes.size());
        for (Entry& entry : this->entries)
        {
            entry.value = entry.previous_value;
            entry.latest_direction = entry.previous_direction;
        }
        this->Advance(input, delta_seconds);
    }

    void InputAxisState::Advance(const PlayInput& input, float delta_seconds)
    {
        const auto& axes = input.axis_settings.axes;
        for (size_t i = 0; i < axes.size(); ++i)
        {
            const InputAxis& axis = axes[i];
            if (axis.type != InputAxisType::KeyOrMouseButton)
            {
                continue;
            }
            Entry& entry = this->entries[i];
            if (IsButtonPressed(input, axis.positive_button, axis.joy_num) ||
                IsButtonPressed(input, axis.alt_positive_button, axis.joy_num))
            {
                entry.latest_direction = 1;
            }
            if (IsButtonPressed(input, axis.negative_button, axis.joy_num) ||
                IsButtonPressed(input, axis.alt_negative_button, axis.joy_num))
            {
                entry.latest_direction = -1;
            }
            const float target = KeyTarget(input, axis, entry.latest_direction);
            if (target == 0.0f)
            {
                entry.value = MoveTowards(entry.value, 0.0f, axis.gravity * delta_seconds);
                continue;
            }
            if (axis.snap && entry.value * target < 0.0f)
            {
                entry.value = 0.0f;
            }
            entry.value = MoveTowards(entry.value, target, axis.sensitivity * delta_seconds);
        }
    }

    void InputAxisState::Reset() noexcept
    {
        for (Entry& entry : this->entries)
        {
            entry = {};
        }
    }

    float InputAxisState::GetValue(const PlayInput& input, std::string_view name) const noexcept
    {
        if (!input.readable)
        {
            return 0.0f;
        }
        const auto& axes = input.axis_settings.axes;
        float result = 0.0f;
        for (size_t i = 0; i < axes.size(); ++i)
        {
            const InputAxis& axis = axes[i];
            if (axis.name != name)
            {
                continue;
            }
            const Entry entry = i < this->entries.size() ? this->entries[i] : Entry{};
            const float value =
                axis.type == InputAxisType::KeyOrMouseButton ? entry.value : GetUnfilteredRawValue(input, axis, entry);
            result = LargerMagnitude(result, Filter(axis, value));
        }
        return result;
    }

    float InputAxisState::GetRawValue(const PlayInput& input, std::string_view name) const noexcept
    {
        if (!input.readable)
        {
            return 0.0f;
        }
        const auto& axes = input.axis_settings.axes;
        float result = 0.0f;
        for (size_t i = 0; i < axes.size(); ++i)
        {
            const InputAxis& axis = axes[i];
            if (axis.name != name)
            {
                continue;
            }
            const Entry entry = i < this->entries.size() ? this->entries[i] : Entry{};
            result = LargerMagnitude(result, Filter(axis, GetUnfilteredRawValue(input, axis, entry)));
        }
        return result;
    }

    float InputAxisState::GetUnfilteredRawValue(const PlayInput& input, const InputAxis& axis,
                                                const Entry& entry) noexcept
    {
        switch (axis.type)
        {
        case InputAxisType::KeyOrMouseButton:
            return KeyTarget(input, axis, entry.latest_direction);
        case InputAxisType::MouseMovement:
            return MouseValue(input, axis.axis) * axis.sensitivity;
        case InputAxisType::JoystickAxis:
            return JoystickValue(input, axis.axis, axis.joy_num) * axis.sensitivity;
        }
        return 0.0f;
    }
}
