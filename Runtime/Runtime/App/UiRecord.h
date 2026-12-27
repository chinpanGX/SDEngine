#pragma once

#include "Runtime/App/FrameLoop.h"

namespace SDEngine::App
{
    // UI を置く画面の大きさを選び、context と今の Scene に入れる。システムの実行の前に、毎フレーム呼ぶ。
    void UpdateUiScreenSize(FrameContext& context);
} // namespace SDEngine::App
