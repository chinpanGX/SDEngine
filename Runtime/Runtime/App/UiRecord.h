#pragma once

#include <cstdint>
#include <optional>

#include "Runtime/App/FrameLoop.h"

namespace SDEngine::App
{
    // UI を置く画面の大きさを選び、context と今の Scene に入れる。システムの実行の前に、毎フレーム呼ぶ。
    void UpdateUiScreenSize(FrameContext& context);

    // 並べる部品が決めた値を、エディタに送る。同じフレームの値になるように、配置を計算したあとに呼ぶ。停止中も送る。
    void SendUiDrivenRects(FrameContext& context);

    // このフレームに描く Image か Text が 1 つ以上ある。
    [[nodiscard]] bool HasUi();

    // このフレームの Text が使う字を用意する。1 フレームに 1 回、どの経路の描画（シーン、UI だけ、Game View）よりも
    // 前に呼ぶ。scene_view の描画がまだ無ければ、何もしない。画像を撮る要求のあるフレームだけ、字がそろうまで待つ
    // （撮った画像に、字の欠けを残さないため）。失敗しても、文字が出ないだけで続ける。
    void PrepareUiGlyphs(FrameContext& context);

    // カメラの無い窓に、黒の上の UI だけを描く。scene_view の描画が作ってあること（CreateSceneRenderer）。
    // 値があれば、その終了コードで終える。
    std::optional<int32_t> RecordUiOnly(FrameContext& context, RenderHardwareInterface::CommandList& commands,
                                        RenderHardwareInterface::Texture& back_buffer);
} // namespace SDEngine::App
