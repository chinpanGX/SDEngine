#pragma once

#include <string>

#include "Core/Result.h"
#include "Runtime/CommandLine.h"

namespace SDEngine
{
    // --debug-widget の値を、エディタの DebugSetWidget と同じ入口でパネルに適用し、受け取った options を返す。
    // 書き込む先はプロセスの中で 1 つの状態なので、解析とは別に呼ぶ。
    [[nodiscard]] Result<CommandLineOptions, std::string> ApplyDebugWidgets(CommandLineOptions options);
}
