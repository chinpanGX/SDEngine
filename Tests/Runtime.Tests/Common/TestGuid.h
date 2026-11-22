#pragma once

#include <array>
#include <cstdint>

#include "Core/Guid.h"

namespace SDEngine::Tests
{
    // n から決まった GUID を作る。テストの GUID を、乱数に頼らず毎回同じ値にするため。
    [[nodiscard]] inline Guid TestGuid(uint32_t n)
    {
        std::array<uint8_t, Guid::BYTE_COUNT> bytes{};
        bytes[12] = static_cast<uint8_t>(n >> 24);
        bytes[13] = static_cast<uint8_t>(n >> 16);
        bytes[14] = static_cast<uint8_t>(n >> 8);
        bytes[15] = static_cast<uint8_t>(n);
        return Guid(bytes);
    }
}
