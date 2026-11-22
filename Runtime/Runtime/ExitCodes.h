#pragma once

#include <cstdint>

// Runtime.exe の終了コード（D-ENG-57）。RunTests.bat がこの値で PASS、FAIL、GOLDEN-STALE、SKIP を分ける。
// 3 は std::abort()（アサートの失敗、捕まえていない例外。D-ENG-48）の終了コードなので、ここでは使わない。
namespace SDEngine::ExitCode
{
    constexpr int32_t PASS = 0;
    constexpr int32_t FAIL = 1;
    constexpr int32_t BAD_ARGUMENTS = 2;
    constexpr int32_t GOLDEN_STALE = 4;
    constexpr int32_t MISSING_DATA = 5;
}
