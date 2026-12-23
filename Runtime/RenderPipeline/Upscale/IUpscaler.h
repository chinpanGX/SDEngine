#pragma once

#include <cstdint>

#include "Core/Math.h"
#include "RenderGraph/RenderGraph.h"
#include "RenderPipeline/Upscale/UpscalerKind.h"

namespace SDEngine::RenderPipeline
{
    struct PostProcessViewState;
    struct TemporalHistory;

    // アップスケーラに渡す、内部解像度の入力。出力の大きさは history の大きさ（出力の大きさで作る）。
    struct UpscaleInputs
    {
        RenderGraph::TextureHandle scene_color;
        RenderGraph::TextureHandle depth;
        RenderGraph::TextureHandle motion_vectors;
        TemporalHistory* history = nullptr;
        uint32_t input_width = 0;
        uint32_t input_height = 0;
        // このフレームの射影に掛けたジッタ（内部解像度の画素の単位）。描いた点はこの分だけずれている。
        Float2 jitter = {};
        // 現在のフレームを混ぜる割合（TAA と同じ）。
        float frame_influence = 0.1f;
    };

    // アップスケーラ（FR-RND-08）。Post Process のパス 14（TAA）の代わりに、内部解像度の Scene Color を
    // 出力の大きさにする。ビューごとに 1 つ持つ（フレームをまたぐ値を持つため）。
    class IUpscaler
    {
      public:
        virtual ~IUpscaler() = default;

        [[nodiscard]] virtual UpscalerKind GetKind() const noexcept = 0;
        // この環境で使えるか。SDK を同梱しない方式は false。
        [[nodiscard]] virtual bool IsAvailable() const noexcept = 0;
        // アップスケールのパスを足し、出力（出力の大きさ）のハンドルを返す。
        [[nodiscard]] virtual RenderGraph::TextureHandle AddUpscalePass(RenderGraph::RenderGraph& graph,
                                                                        PostProcessViewState& state,
                                                                        const UpscaleInputs& inputs) = 0;
    };
}
