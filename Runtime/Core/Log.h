#pragma once

#include <string_view>

namespace SDEngine
{
    // 行ごとに書き出す。RunTests.bat が Build/test-log.txt に残すので、落ちても途中までは残るようにするため。
    void LogInfo(std::string_view message);
    void LogWarning(std::string_view message);
    void LogError(std::string_view message);
}
