#pragma once

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <system_error>

#include "Core/Guid.h"
#include "Core/Reflection/ValueTypes.h"

// Volume のパラメータの値を、ヒープを確保せずに表示用の文字にする。Rendering Debugger の「Volume」パネルが、
// ゲーム画面のオーバーレイの一定の間隔の読み直しで使う。列挙の値は、型情報が要るので
// VolumeComponentRegistration.h に書く。
namespace SDEngine::RenderPipeline
{
    // 呼び出し側が持つ決まった大きさのバッファに、文字を足していく。入りきらない分は切る。
    class VolumeValueText
    {
      public:
        explicit VolumeValueText(std::span<char> buffer) noexcept : buffer(buffer)
        {
        }

        void Append(std::string_view text) noexcept
        {
            const size_t count = std::min(text.size(), this->buffer.size() - this->length);
            std::copy_n(text.data(), count, this->buffer.data() + this->length);
            this->length += count;
        }

        // 小数点以下 3 桁。その書き方で入りきらない大きさの数は、いちばん短い書き方にする。
        void AppendFixed(double value) noexcept
        {
            char* const first = this->buffer.data() + this->length;
            char* const last = this->buffer.data() + this->buffer.size();
            std::to_chars_result result = std::to_chars(first, last, value, std::chars_format::fixed, FRACTION_DIGITS);
            if (result.ec != std::errc{})
            {
                result = std::to_chars(first, last, value);
            }
            if (result.ec == std::errc{})
            {
                this->length = static_cast<size_t>(result.ptr - this->buffer.data());
            }
        }

        void AppendInteger(int64_t value) noexcept
        {
            const std::to_chars_result result =
                std::to_chars(this->buffer.data() + this->length, this->buffer.data() + this->buffer.size(), value);
            if (result.ec == std::errc{})
            {
                this->length = static_cast<size_t>(result.ptr - this->buffer.data());
            }
        }

        // 2 桁の 16 進。digits は 16 文字（"0123456789abcdef" か、その大文字）。
        void AppendHexByte(uint8_t value, std::string_view digits) noexcept
        {
            const char text[2] = {digits[value >> 4], digits[value & 0x0F]};
            this->Append(std::string_view(text, sizeof(text)));
        }

        [[nodiscard]] std::string_view GetText() const noexcept
        {
            return {this->buffer.data(), this->length};
        }

      private:
        static constexpr int32_t FRACTION_DIGITS = 3;

        std::span<char> buffer;
        size_t length = 0;
    };

    // Guid::ToString と同じ文字（小文字の 16 進を 32 文字）。
    inline void AppendGuidText(VolumeValueText& text, const Guid& guid) noexcept
    {
        for (const uint8_t byte : guid.GetBytes())
        {
            text.AppendHexByte(byte, "0123456789abcdef");
        }
    }

    // リニアの 0〜1 を sRGB の 0〜255 にする。
    [[nodiscard]] inline uint8_t VolumeColorToSrgbByte(float linear) noexcept
    {
        const float clamped = std::clamp(linear, 0.0f, 1.0f);
        const float encoded =
            clamped <= 0.0031308f ? clamped * 12.92f : 1.055f * std::pow(clamped, 1.0f / 2.4f) - 0.055f;
        return static_cast<uint8_t>(std::lround(std::clamp(encoded, 0.0f, 1.0f) * 255.0f));
    }

    inline void AppendVolumeValue(VolumeValueText& text, bool value) noexcept
    {
        text.Append(value ? "true" : "false");
    }

    inline void AppendVolumeValue(VolumeValueText& text, float value) noexcept
    {
        text.AppendFixed(value);
    }

    inline void AppendVolumeValue(VolumeValueText& text, const Vector2& value) noexcept
    {
        text.Append("[");
        text.AppendFixed(value.x);
        text.Append(", ");
        text.AppendFixed(value.y);
        text.Append("]");
    }

    inline void AppendVolumeValue(VolumeValueText& text, const Vector4& value) noexcept
    {
        text.Append("[");
        text.AppendFixed(value.x);
        text.Append(", ");
        text.AppendFixed(value.y);
        text.Append(", ");
        text.AppendFixed(value.z);
        text.Append(", ");
        text.AppendFixed(value.w);
        text.Append("]");
    }

    // sRGB の #RRGGBB（アルファは出さない）。
    inline void AppendVolumeValue(VolumeValueText& text, const Color& value) noexcept
    {
        text.Append("#");
        for (const float channel : {value.r, value.g, value.b})
        {
            text.AppendHexByte(VolumeColorToSrgbByte(channel), "0123456789ABCDEF");
        }
    }

    // アセットの GUID。参照が無ければ "(none)"。
    inline void AppendVolumeValue(VolumeValueText& text, const AssetRef& value) noexcept
    {
        if (value.guid == Guid{})
        {
            text.Append("(none)");
            return;
        }
        AppendGuidText(text, value.guid);
    }

    // キーの数だけを出す（キーの中身は、オーバーレイの表の 1 つのセルには入らない）。
    inline void AppendVolumeValue(VolumeValueText& text, const Curve& value) noexcept
    {
        text.AppendInteger(static_cast<int64_t>(value.keys.size()));
        text.Append(" keys");
    }
}
