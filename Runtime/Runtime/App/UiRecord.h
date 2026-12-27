#pragma once

#include <cstdint>
#include <optional>

#include "Runtime/App/FrameLoop.h"

namespace SDEngine::App
{
    // UI を置く画面の大きさを選び、context と今の Scene に入れる。システムの実行の前に、毎フレーム呼ぶ。
    void UpdateUiScreenSize(FrameContext& context);

    // このフレームに描く Image が 1 つ以上ある。
    [[nodiscard]] bool HasUi();

    // カメラの無い窓に、黒の上の UI だけを描く。scene_view の描画が作ってあること（CreateSceneRenderer）。
    // 値があれば、その終了コードで終える。
    std::optional<int32_t> RecordUiOnly(FrameContext& context, RenderHardwareInterface::CommandList& commands,
                                        RenderHardwareInterface::Texture& back_buffer);
} // namespace SDEngine::App
