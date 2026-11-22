#pragma once

#include <array>
#include <compare>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace SDEngine
{
    // 128bit の ID。エンティティとアセットで同じ形式（U-04、D-CNV-07）。
    // 発番はエディタが行う（U-04）ので、ランタイムは乱数で作らない。
    // バイトは、文字の表記（02_規約 §3.3）の順に持つ（通信のハッシュも、この順の 16 バイトを使う）。
    class Guid
    {
      public:
        static constexpr uint32_t BYTE_COUNT = 16;

        // すべて 0 の GUID。
        constexpr Guid() noexcept = default;

        constexpr explicit Guid(const std::array<uint8_t, BYTE_COUNT>& value) noexcept : bytes(value)
        {
        }

        // ハイフンなし、小文字の 16 進数 32 桁だけを受ける（02_規約 §3.3）。ほかの形は std::nullopt。
        [[nodiscard]] static std::optional<Guid> Parse(std::string_view text) noexcept;

        // ハイフンなし、小文字の 16 進数 32 桁。
        [[nodiscard]] std::string ToString() const;

        [[nodiscard]] std::span<const uint8_t> GetBytes() const noexcept
        {
            return this->bytes;
        }

        [[nodiscard]] constexpr auto operator<=>(const Guid&) const noexcept = default;
        [[nodiscard]] constexpr bool operator==(const Guid&) const noexcept = default;

      private:
        std::array<uint8_t, BYTE_COUNT> bytes{};
    };

    // std::unordered_map のキーに Guid を使うためのハッシュ。
    struct GuidHash
    {
        // size_t は変数ではなく、標準のハッシュが決めた戻り値の型なので、そのまま使う。
        [[nodiscard]] size_t operator()(const Guid& guid) const noexcept;
    };
}
