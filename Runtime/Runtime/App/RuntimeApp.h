#pragma once

#include <cstdint>

#include "Runtime/CommandLine.h"

namespace SDEngine::App
{
    // 通常の起動（エディタにつなぐか、単体の窓）の全体。--emit-protocol と --scene はここへ入る前に分ける。
    // 部品（SceneSource、EditorConnection、GraphicsContext、SceneViewTools、DebugTools、SceneRender）は、この中の
    // 局所変数が持つ。作る順の逆に壊れるので、device と frames より後に作るものは先に壊れる。
    int32_t RunApp(const CommandLineOptions& options);
} // namespace SDEngine::App
