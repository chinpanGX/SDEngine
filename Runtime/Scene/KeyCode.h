#pragma once

#include <cstdint>

namespace SDEngine::Scene
{
    // Unity の KeyCode と同じ名前のキー。値は、Windows の仮想キーコードと同じにしてある（左右の修飾キーは
    // VK_LSHIFT などの値）。ゲームパッドのボタンは、仮想キーコードの範囲（0〜255）の外に置く。
    enum class KeyCode : int32_t
    {
        None = 0,
        Mouse0 = 0x01,
        Mouse1 = 0x02,
        Mouse2 = 0x04,
        Backspace = 0x08,
        Tab = 0x09,
        Return = 0x0D,
        Escape = 0x1B,
        Space = 0x20,
        PageUp = 0x21,
        PageDown = 0x22,
        End = 0x23,
        Home = 0x24,
        LeftArrow = 0x25,
        UpArrow = 0x26,
        RightArrow = 0x27,
        DownArrow = 0x28,
        Insert = 0x2D,
        Delete = 0x2E,
        Alpha0 = 0x30,
        Alpha1,
        Alpha2,
        Alpha3,
        Alpha4,
        Alpha5,
        Alpha6,
        Alpha7,
        Alpha8,
        Alpha9,
        A = 0x41,
        B,
        C,
        D,
        E,
        F,
        G,
        H,
        I,
        J,
        K,
        L,
        M,
        N,
        O,
        P,
        Q,
        R,
        S,
        T,
        U,
        V,
        W,
        X,
        Y,
        Z,
        Keypad0 = 0x60,
        Keypad1,
        Keypad2,
        Keypad3,
        Keypad4,
        Keypad5,
        Keypad6,
        Keypad7,
        Keypad8,
        Keypad9,
        F1 = 0x70,
        F2,
        F3,
        F4,
        F5,
        F6,
        F7,
        F8,
        F9,
        F10,
        F11,
        F12,
        LeftShift = 0xA0,
        RightShift = 0xA1,
        LeftControl = 0xA2,
        RightControl = 0xA3,
        LeftAlt = 0xA4,
        RightAlt = 0xA5,
        // どのゲームパッドかを問わないボタン。番号は XInput の wButtons のビットの位置。
        JoystickButton0 = 0x100,
        JoystickButton1,
        JoystickButton2,
        JoystickButton3,
        JoystickButton4,
        JoystickButton5,
        JoystickButton6,
        JoystickButton7,
        JoystickButton8,
        JoystickButton9,
        JoystickButton10,
        JoystickButton11,
        JoystickButton12,
        JoystickButton13,
        JoystickButton14,
        JoystickButton15,
    };

    inline constexpr int32_t JOYSTICK_BUTTON_COUNT = 16;

    // KeyCode が指すキーの、入力に届く仮想キーコード。ゲームパッドのボタンは -1。
    // ウィンドウの WM_KEYDOWN は左右の修飾キーを分けない（VK_SHIFT などで届く）ので、左右とも同じ値にする。
    [[nodiscard]] constexpr int32_t ToVirtualKey(KeyCode key) noexcept
    {
        switch (key)
        {
        case KeyCode::LeftShift:
        case KeyCode::RightShift:
            return 0x10;
        case KeyCode::LeftControl:
        case KeyCode::RightControl:
            return 0x11;
        case KeyCode::LeftAlt:
        case KeyCode::RightAlt:
            return 0x12;
        default:
            break;
        }
        const auto value = static_cast<int32_t>(key);
        return value >= static_cast<int32_t>(KeyCode::JoystickButton0) ? -1 : value;
    }

    // ゲームパッドのボタンの番号（0〜15）。ゲームパッドのボタンでなければ -1。
    [[nodiscard]] constexpr int32_t ToJoystickButton(KeyCode key) noexcept
    {
        const int32_t index = static_cast<int32_t>(key) - static_cast<int32_t>(KeyCode::JoystickButton0);
        return index >= 0 && index < JOYSTICK_BUTTON_COUNT ? index : -1;
    }
}
