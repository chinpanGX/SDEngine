#pragma once

#include <cstdint>

#include "Runtime/CommandLine.h"

namespace SDEngine::App
{
    int32_t RunHeadless(const CommandLineOptions& options);
    // --visual-item: 撮った画像の組を判定する。描かない。
    int32_t RunVisualJudgement(const CommandLineOptions& options);
} // namespace SDEngine::App
