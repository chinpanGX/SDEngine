#pragma once

#include <cstddef>
#include <cstdint>

#include "Core/Math.h"
#include "RenderPipeline/Shadows/ShadowSettings.h"

namespace SDEngine::RenderPipeline
{
    // 影の定数。アップロードのリングに、フレームごとに 1 つ書く（FrameConstants は 256 バイトで空きが無い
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
        // バイアスは影を描く側で掛けるので、受け手の定数には持たない。Shadows.hlsli の SHADOW_BIAS（320）の枠は、
        // Directional の影のフィルタ（DirectionalShadowFilter の値）と、PCSS の tan(太陽の視直径) に使う（FR-RND-09）。
        uint32_t directional_filter = 0;
        float pcss_tan_angular_diameter = 0.0f;
        // 1 / SHADOW_ATLAS_SIZE。
        float atlas_inverse_size = 0.0f;
        // Directional の PCF の窓の半径（テクセル）。
        uint32_t directional_pcf_radius = 2;
    };
    static_assert(sizeof(ShadowConstants) == 336);
    static_assert(offsetof(ShadowConstants, cascade_far) == 256);
    static_assert(offsetof(ShadowConstants, camera_forward_depth) == 288);
    static_assert(offsetof(ShadowConstants, cascade_count) == 304);
    static_assert(offsetof(ShadowConstants, atlas_inverse_size) == 328);

    // アトラスのタイル 1 枚分（96 バイト）。
    struct ShadowTileGpu
    {
        Matrix4x4 view_projection;
        // アトラスの中の左上と大きさ（0..1）。
        Float2 uv_offset;
        float uv_size = 0.0f;
        // 距離 1 での 1 テクセルのワールドの大きさ（m）。
        float texel_size_at_unit_distance = 0.0f;
        // バイアスは影を描く側で掛けるので持たない。96 バイトの並びを保つ詰め物。
        float padding[4] = {};
    };
    static_assert(sizeof(ShadowTileGpu) == 96);

    // 影の PSO のラスタライザの深度バイアス（Depth Bias）の段。Depth Bias（0〜10）を 0.5 刻みにまるめて、段ごとに PSO
    // を 作っておく（D3D12 の深度バイアスは PSO に固定のため。ライトごとの値は、段の PSO を選んで掛ける）。
    constexpr uint32_t SHADOW_DEPTH_BIAS_LEVELS = 21;
    constexpr float SHADOW_DEPTH_BIAS_STEP = 0.5f;
    // Depth Bias 1 あたりの、DepthBias（整数。D32_FLOAT では 2^-24 前後の単位）と
    // SlopeScaledDepthBias（テクセルの傾きの倍数）。傾きに比例する側を主にする。
    // 出典: Unity URP 17 の ShadowUtils.GetShadowBias と Shadows.hlsl の ApplyShadowBias。Unity は depth bias を
    // ワールドで光の向きにずらす（影のテクセルの大きさに比例）。ここでは同じ性質を、ラスタライザの深度バイアス
    // （傾きに比例）で近似する。掛ける定数は、test_shadows でアクネが出ない最小になるよう決めた値。
    constexpr int32_t SHADOW_DEPTH_BIAS_UNITS = 16384;
    constexpr float SHADOW_SLOPE_BIAS_PER_UNIT = 4.0f;

    [[nodiscard]] constexpr uint32_t ShadowDepthBiasLevel(float depth_bias) noexcept
    {
        const float level = depth_bias / SHADOW_DEPTH_BIAS_STEP + 0.5f;
        if (!(level > 0.0f))
        {
            return 0;
        }
        return level >= static_cast<float>(SHADOW_DEPTH_BIAS_LEVELS - 1) ? SHADOW_DEPTH_BIAS_LEVELS - 1
                                                                         : static_cast<uint32_t>(level);
    }

    // 影を持たないライトの PunctualLightGpu::shadow_index。
    constexpr uint32_t NO_SHADOW_INDEX = 0xFFFFFFFFu;
}
