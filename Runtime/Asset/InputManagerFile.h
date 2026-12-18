#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "Core/Result.h"

namespace SDEngine::Asset
{
    enum class InputAxisType : int32_t
    {
        KeyOrMouseButton = 0,
        MouseMovement = 1,
        JoystickAxis = 2,
    };

    // 入力の設定の軸の 1 つ（Unity の Input Manager の m_Axes の要素と同じ項目）。
    // ボタンの名前は Unity と同じ文字列のまま持つ（"left shift"、"mouse 0"、"joystick button 12"）。
    struct InputAxis
    {
        std::string name;
        std::string negative_button;
        std::string positive_button;
        std::string alt_negative_button;
        std::string alt_positive_button;
        float gravity = 0.0f;
        float dead = 0.0f;
        float sensitivity = 0.0f;
        bool snap = false;
        bool invert = false;
        InputAxisType type = InputAxisType::KeyOrMouseButton;
        int32_t axis = 0;
        // 0 はすべてのゲームパッド、1〜4 は XInput の 0〜3 番。
        int32_t joy_num = 0;

        bool operator==(const InputAxis&) const = default;
    };

    struct InputManagerError
    {
        std::string message;
    };

    // 新しく作ったアセットと、アセットが無いときの軸。エディタの InputAxisOptions.DefaultAxes と同じ表。
    // 同じ名前の軸（キーボードとゲームパッドの Horizontal など）があるので、名前の辞書にせず並びで持つ。
    [[nodiscard]] const std::vector<InputAxis>& DefaultInputAxes();

    // 入力の設定（InputManager.asset）の YAML を読み、軸の並びにする。最上位の鍵が InputManager でないとき、
    // YAML として読めないとき、種類の値が範囲の外のときは InputManagerError。rapidyaml
    // の例外は、この関数の中で捕まえる。
    [[nodiscard]] Result<std::vector<InputAxis>, InputManagerError> LoadInputManager(std::string_view yaml);

    [[nodiscard]] Result<std::vector<InputAxis>, InputManagerError> LoadInputManagerFile(
        const std::filesystem::path& path);
}
