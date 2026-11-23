#pragma once

#include <cstdint>
#include <string>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/TestFiles.h"

namespace SDEngine::Tests
{
    // Tests/Data/Sync/ のファイル（C# のテストと共有。D-TST-09）。読めなければテストを止める。
    [[nodiscard]] inline std::string ReadSyncData(const char* name)
    {
        const std::string text = ReadAllBytes(FindRepositoryRoot() / "Tests/Data/Sync" / name);
        REQUIRE_FALSE(text.empty());
        return text;
    }

    [[nodiscard]] inline nlohmann::json ReadSyncJson(const char* name)
    {
        return nlohmann::json::parse(ReadSyncData(name));
    }

    // 16 桁の 16 進数を、メッセージの int64（uint64 のビット列）にする。
    [[nodiscard]] inline int64_t HexToInt64(const std::string& hex)
    {
        return static_cast<int64_t>(std::stoull(hex, nullptr, 16));
    }
}
