#pragma once

#include <cstdint>
#include <optional>

#include "RenderHardwareInterface/Texture.h"

namespace SDEngine::App
{
    struct FrameContext;

    // 裏で読むシーンのアセットの転送を、1 フレームの上限まで進める。読んでいなければ何もしない。
    // シーンを描かないフレーム（UI だけの画面、カメラの無いフレーム）でも進めるので、描画の分岐の前で呼ぶ。
    // 材質の表がまだ無ければ、描画を作る。作れなければ、終了コードを返す。
    std::optional<int32_t> UpdateScenePreload(FrameContext& context, RenderHardwareInterface::Texture& back_buffer);
} // namespace SDEngine::App
