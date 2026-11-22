#include "pch.h"
#include "Core/Guid.h"

namespace SDEngine
{
    namespace
    {
        constexpr char HEX_DIGITS[] = "0123456789abcdef";
        constexpr uint32_t TEXT_LENGTH = Guid::BYTE_COUNT * 2;

        // 小文字の 16 進数の 1 文字を値にする。ほかの文字は -1。
        constexpr int32_t HexValue(char c) noexcept
        {
            if (c >= '0' && c <= '9')
            {
                return c - '0';
            }
            if (c >= 'a' && c <= 'f')
            {
                return c - 'a' + 10;
            }
            return -1;
        }
    }

    std::optional<Guid> Guid::Parse(std::string_view text) noexcept
    {
        if (text.size() != static_cast<size_t>(TEXT_LENGTH))
        {
            return std::nullopt;
        }
        std::array<uint8_t, BYTE_COUNT> bytes{};
        for (uint32_t i = 0; i < BYTE_COUNT; ++i)
        {
            const int32_t high = HexValue(text[i * 2]);
            const int32_t low = HexValue(text[i * 2 + 1]);
            if (high < 0 || low < 0)
            {
                return std::nullopt;
            }
            bytes[i] = static_cast<uint8_t>((high << 4) | low);
        }
        return Guid(bytes);
    }

    std::string Guid::ToString() const
    {
        std::string text;
        text.reserve(TEXT_LENGTH);
        for (const uint8_t byte : this->bytes)
        {
            text.push_back(HEX_DIGITS[byte >> 4]);
            text.push_back(HEX_DIGITS[byte & 0x0F]);
        }
        return text;
    }

    size_t GuidHash::operator()(const Guid& guid) const noexcept
    {
        // FNV-1a。16 バイトを順に混ぜる。
        size_t hash = 14695981039346656037ull;
        for (const uint8_t byte : guid.GetBytes())
        {
            hash ^= byte;
            hash *= 1099511628211ull;
        }
        return hash;
    }
}
