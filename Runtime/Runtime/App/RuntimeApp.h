#pragma once

#include <cstdint>

#include "Runtime/CommandLine.h"

namespace SDEngine::App
{
    // 通常の起動（エディタにつなぐか、単体の窓）の全体。--emit-protocol と --scene はここへ入る前に分ける。
    // 部品（SceneSource、EditorConnection、GraphicsContext、SceneViewTools、DebugTools、SceneRender）は、この中の
    // 局所変数が持つ。作る順の逆に壊れるので、device と frames より後に作るものは先に壊れる。
    int32_t RunApp(const CommandLineOptions& options);

    // 配ったゲームとしての起動。options.project_dir（Runtime.exe のフォルダ）の player.json が指す最初のシーンを読み、
    // RunApp と同じ部品で、窓に再生する。窓のキー、マウス、フォーカスを、再生中の入力につなぐ。
    // player.json か最初のシーンを読めなければ、窓を出さずに ExitCode::BAD_ARGUMENTS を返す。
    int32_t RunPlayer(const CommandLineOptions& options);
} // namespace SDEngine::App
