#pragma once

#include "Core/InputCollector.h"
#include "Core/Window.h"

namespace SDEngine::App
{
    // 最上位の窓の入力とフォーカスを、再生中の入力（PlayInput::collector）に渡す。
    // 窓を作ったスレッドで呼ぶ。collector は、窓より長く生きていること。
    void ConnectPlayerInput(Window& window, InputCollector& collector);
} // namespace SDEngine::App
