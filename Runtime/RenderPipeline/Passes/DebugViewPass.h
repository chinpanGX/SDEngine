#pragma once

#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/Debug/DrawMode.h"
#include "RenderPipeline/Passes/DeferredPassData.h"

namespace SDEngine::RenderPipeline
{
    // デバッグ表示（FR-SV-08）。Deferred Lighting から Tonemap までの代わりに登録する。GBuffer から mode の項目を、
    // 線形の値のまま R16G16B16A16_FLOAT のデバッグの描画先（data.debug_view）に書き、続けて出力へ写す。露出と
    // トーンマップは通さない。AddGBufferPass のあとに呼ぶ。mode は None 以外。
    void AddDebugViewPass(RenderGraph::RenderGraph& graph, RenderGraph::TextureHandle output, DebugViewMode mode,
                          DeferredPassData& data);
}
