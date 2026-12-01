#pragma once

#include <cstdint>

namespace SDEngine::App
{
    // --print-environment（NFR-01、D-EDT-16）。動作環境を stdout に「名前=値」で 1 行ずつ出して終える。
    // 出す行: os_build、adapter、driver、raytracing_tier（"1.1" の形。非対応は "0.0"）。RunTests.bat の環境の節が読む。
    int32_t PrintEnvironment();
} // namespace SDEngine::App
