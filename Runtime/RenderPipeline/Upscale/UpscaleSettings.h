#pragma once

#include <cstdint>
#include <vector>

#include "RenderPipeline/Upscale/UpscalerKind.h"

namespace SDEngine::RenderPipeline
{
    // 画素の大きさ（幅、高さ）。
    struct Uint2
    {
        uint32_t x = 0;
        uint32_t y = 0;

        friend bool operator==(const Uint2&, const Uint2&) = default;
    };

    inline constexpr float kMinRenderScale = 0.5f;
    inline constexpr float kMaxRenderScale = 1.0f;

    // Render Pipeline Asset から渡すアップスケールの設定。
    struct UpscaleSettings
    {
        float render_scale = 1.0f;
        std::vector<UpscalerKind> priority{kDefaultUpscalerPriority.begin(), kDefaultUpscalerPriority.end()};
    };

    // Render Scale を 0.5〜1.0 に切って、内部解像度を求める。各辺は 2 の倍数に丸め、最小 2。
    [[nodiscard]] Uint2 ComputeInternalResolution(Uint2 output, float render_scale) noexcept;

    // 1.0 のときはアップスケーラを使わず、FR-RND-06 の TAA のまま（FR-RND-08 決めたこと 6）。
    [[nodiscard]] bool IsUpscaling(float render_scale) noexcept;
}
