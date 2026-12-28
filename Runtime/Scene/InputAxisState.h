#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

#include "Asset/InputManagerFile.h"

namespace SDEngine::Scene
{
    struct PlayInput;

    // 入力の設定のボタンの名前（Unity と同じ文字列）を読んだ結果。
    struct InputButton
    {
        enum class Kind : uint8_t
        {
            None,
            Key,
            Joystick,
        };

        Kind kind = Kind::None;
        // Key では仮想キーコード、Joystick ではボタンの番号（0〜15）。
        int32_t code = 0;
        // Joystick のゲームパッドの番号（XInput の 0〜3）。-1 はすべてのゲームパッド。
        int32_t pad = -1;
    };

    enum class ButtonPhase : uint8_t
    {
        // 押したまま。
        Held,
        // このフレームに押した。
        Pressed,
        // このフレームに離した。
        Released,
    };

    // "right"、"left shift"、"mouse 0"、"[3]"、"joystick button 12"、"joystick 2 button 3" などを読む。
    // 空の文字列と、知らない名前は None。ヒープを確保しない。
    [[nodiscard]] InputButton ParseInputButton(std::string_view name) noexcept;

    // 読める状態（PlayInput::readable）でなければ偽。
    [[nodiscard]] bool TestInputButton(const PlayInput& input, InputButton button, ButtonPhase phase) noexcept;

    // 軸の値。項目（Gravity、Sensitivity、Snap、Dead）の効き方を、Unity の Input Manager に合わせる。
    // キーとボタンの軸は、前のフレームの値から近づけるので、
    // PlayInputSystem が、読めるフレームごとに Update で進める。値は axis_settings の軸と同じ並びで持つ。
    class InputAxisState
    {
      public:
        // 軸の数が変わったときだけ確保する。
        void Update(const PlayInput& input, float delta_seconds);

        // 直前の Update の前の値に戻し、今の input で進め直す（UI
        // がマウスのボタンを隠したあとに、その分を軸から除くため）。
        void Reapply(const PlayInput& input, float delta_seconds);

        // 値をすべて 0 にする（読めないフレームのあとに、前の値から始めないため）。
        void Reset() noexcept;

        // 同じ名前の軸が複数あるときは、絶対値の最も大きい値。名前の軸が無ければ 0。
        [[nodiscard]] float GetValue(const PlayInput& input, std::string_view name) const noexcept;
        // 平滑化しない値。
        [[nodiscard]] float GetRawValue(const PlayInput& input, std::string_view name) const noexcept;

      private:
        struct Entry
        {
            // 平滑化した値（invert と dead を掛ける前）。
            float value = 0.0f;
            // 正と負の両方を押しているときに使う、あとから押した向き（1 か -1）。
            int8_t latest_direction = 1;
            // 直前の Update の前の値。Reapply が戻す。
            float previous_value = 0.0f;
            int8_t previous_direction = 1;
        };

        void Advance(const PlayInput& input, float delta_seconds);

        // invert と dead を掛ける前の、平滑化しない値。
        [[nodiscard]] static float GetUnfilteredRawValue(const PlayInput& input, const Asset::InputAxis& axis,
                                                         const Entry& entry) noexcept;

        std::vector<Entry> entries;
    };
}
