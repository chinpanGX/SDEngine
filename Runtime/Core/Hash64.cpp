#include "pch.h"
#include "Core/Hash64.h"

namespace SDEngine
{
    namespace
    {
        constexpr uint64_t FNV_OFFSET_BASIS = 0xcbf29ce484222325ull;
        constexpr uint64_t FNV_PRIME = 0x100000001b3ull;
    }

    uint64_t Mix64(uint64_t value) noexcept
    {
        value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ull;
        value = (value ^ (value >> 27)) * 0x94d049bb133111ebull;
        return value ^ (value >> 31);
    }

    uint64_t Hash64(std::span<const std::byte> bytes) noexcept
    {
        uint64_t hash = FNV_OFFSET_BASIS;
        for (const std::byte byte : bytes)
        {
            hash ^= std::to_integer<uint64_t>(byte);
            hash *= FNV_PRIME;
        }
        return Mix64(hash);
    }

    uint64_t Hash64(std::string_view text) noexcept
    {
        return Hash64(std::as_bytes(std::span(text)));
    }

    std::string FormatHash(uint64_t hash)
    {
        return std::format("{:016x}", hash);
    }
}
