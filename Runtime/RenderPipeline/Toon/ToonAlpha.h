#pragma once

#include <cstdint>

#include "Asset/Vrm/MToonMaterialDesc.h"

namespace SDEngine::RenderPipeline
{
    // MToon の物体を描くパス（レンダーパスの一覧の番号に対応）。
    enum class ToonPass : uint8_t
    {
        ToonForward, // パス 9
        Transparent, // パス 13
    };

    // アルファの決め方の入力（MToonMaterialDesc から取る）。
    struct ToonAlphaInput
    {
        Asset::AlphaMode alpha_mode = Asset::AlphaMode::Opaque;
        float alpha_cutoff = 0.5f;
        bool transparent_with_z_write = false;
        int32_t render_queue_offset_number = 0;
    };

    // アルファモードから決まる描き方。
    struct ToonAlphaState
    {
        ToonPass pass = ToonPass::ToonForward;
        // Depth Prepass に入れ、ステンシルに印を書くか。BLEND は transparentWithZWrite でも入れない。
        bool in_depth_prepass = true;
        bool blend = false;
        bool alpha_test = false;
        // 透明のパスで深度を書くか（Toon Forward は深度を書かないので、ここでは BLEND のときだけ見る）。
        bool depth_write = false;
        // 透明の並べ替えの第 1 の鍵（小さいほど先に描く）。
        int32_t queue_offset = 0;
    };

    [[nodiscard]] ToonAlphaState ResolveToonAlphaState(const ToonAlphaInput& input) noexcept;
}
