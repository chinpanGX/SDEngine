#pragma once

#include <cstddef>
#include <cstdint>

#include "Core/Math.h"
#include "RenderPipeline/Shadows/ShadowSettings.h"

namespace SDEngine::RenderPipeline
{
    // 影の定数（FR-RND-04）。アップロードのリングに、フレームごとに 1 つ書く（FrameConstants は 256 バイトで空きが無い
    // ため別にする）。Shaders/Shadows.hlsli の SHADOW_* と同じ並び。直後に ShadowTileGpu の並びが続く。
    struct ShadowConstants
    {
        // Directional のカスケードごとのワールドから影のクリップ空間へ（行ベクトル）。
        Matrix4x4 cascade_view_projection[MAX_SHADOW_CASCADES];
        // カスケードごとの奥の端（カメラからのビュー深度。m）。
        float cascade_far[MAX_SHADOW_CASCADES] = {};
        // カスケードごとの 1 テクセルのワールドの大きさ（m）。
        float cascade_texel_size[MAX_SHADOW_CASCADES] = {};
        // ビュー深度 = dot(world, xyz) + w（カメラの前向き）。
        Float4 camera_forward_depth;
        // 0 なら Directional の影なし。
        uint32_t cascade_count = 0;
        uint32_t cascade_srv = 0;
        uint32_t atlas_srv = 0;
        uint32_t comparison_sampler = 0;
        // Directional の深度バイアスと法線バイアス（テクセルの倍数）。
        float directional_depth_bias = 1.0f;
        float directional_normal_bias = 1.0f;
        // 1 / SHADOW_ATLAS_SIZE。
        float atlas_inverse_size = 0.0f;
        uint32_t padding = 0;
    };
    static_assert(sizeof(ShadowConstants) == 336);
    static_assert(offsetof(ShadowConstants, cascade_far) == 256);
    static_assert(offsetof(ShadowConstants, camera_forward_depth) == 288);
    static_assert(offsetof(ShadowConstants, cascade_count) == 304);
    static_assert(offsetof(ShadowConstants, directional_depth_bias) == 320);

    // アトラスのタイル 1 枚分（96 バイト）。
    struct ShadowTileGpu
    {
        Matrix4x4 view_projection;
        // アトラスの中の左上と大きさ（0..1）。
        Float2 uv_offset;
        float uv_size = 0.0f;
        // 距離 1 での 1 テクセルのワールドの大きさ（m）。
        float texel_size_at_unit_distance = 0.0f;
        // ライトの深度バイアスと法線バイアス（テクセルの倍数）。
        float depth_bias = 1.0f;
        float normal_bias = 1.0f;
        float padding[2] = {};
    };
    static_assert(sizeof(ShadowTileGpu) == 96);

    // 影を持たないライトの PunctualLightGpu::shadow_index。
    constexpr uint32_t NO_SHADOW_INDEX = 0xFFFFFFFFu;
}
