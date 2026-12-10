#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>

#include "Core/Math.h"

namespace SDEngine::RenderPipeline
{
    // Shaders/DrawCommon.hlsli と DeferredLighting.hlsl の「フレームの定数」の並び（336 バイト）。アップロードの
    // リングに、フレームごとに 1 つ書く。行列は行ベクトル、行優先（v * M）。
    struct FrameConstants
    {
        Matrix4x4 view_projection;
        // 前のフレームのビュー射影（モーションベクトル用）。
        Matrix4x4 previous_view_projection;
        Matrix4x4 inverse_view_projection;
        Float3 camera_position;
        uint32_t sampler_index;
        // 光へ向かう向き（Directional）。
        Float3 to_light;
        float padding0;
        // 色 x 強さ。光が無いときは 0。
        Float3 light_radiance;
        uint32_t exposure_buffer_index; // 露出のバッファの SRV の番号（0 なら掛けない）
        // 幅、高さ、1 / 幅、1 / 高さ。
        Float4 screen;
        // ジッタを掛けたビュー射影。ラスタライズの位置（SV_Position）だけに使う。モーションベクトルと
        // 画面からの復元は、ジッタなしの view_projection と inverse_view_projection を使う。TAA でないときは
        // view_projection と同じ。
        Matrix4x4 jittered_view_projection;
        // このフレームのジッタ（画素の単位。左上が原点、y は下向き）。TAA でないときは 0。
        Float2 jitter;
        Float2 padding1;
    };
    static_assert(sizeof(FrameConstants) == 336);
    static_assert(offsetof(FrameConstants, jittered_view_projection) == 256);
    static_assert(offsetof(FrameConstants, jitter) == 320);
    static_assert(offsetof(FrameConstants, inverse_view_projection) == 128);
    static_assert(offsetof(FrameConstants, camera_position) == 192);
    static_assert(offsetof(FrameConstants, to_light) == 208);
    static_assert(offsetof(FrameConstants, light_radiance) == 224);
    static_assert(offsetof(FrameConstants, exposure_buffer_index) == 236);
    static_assert(offsetof(FrameConstants, screen) == 240);

    // 物体 1 回の描画の定数（176 バイト）。DrawCommon.hlsli の OBJECT_* と同じ並び。ワールド行列は、アフィン変換の
    // 最後の列（0, 0, 0, 1）を省き、列ごとの 3 本の float4 で持つ。
    struct ObjectConstants
    {
        Float4 world_column0;
        Float4 world_column1;
        Float4 world_column2;
        Float4 previous_world_column0;
        Float4 previous_world_column1;
        Float4 previous_world_column2;
        Float4 base_color;
        Float4 emission_color;
        float metallic;
        float smoothness;
        float occlusion_strength;
        // これより小さいアルファの画素を捨てる。0 は捨てない。
        float alpha_cutoff;
        uint32_t base_texture;
        uint32_t metallic_gloss_texture;
        uint32_t occlusion_texture;
        uint32_t emission_texture;
        uint32_t flags;
        // 法線マップ（線形）。OBJECT_FLAG_NORMAL_MAP が立っているときだけ読む。
        uint32_t normal_texture;
        float normal_scale;
        uint32_t padding;
    };
    static_assert(sizeof(ObjectConstants) == 176);
    static_assert(offsetof(ObjectConstants, base_color) == 96);
    static_assert(offsetof(ObjectConstants, metallic) == 128);
    static_assert(offsetof(ObjectConstants, base_texture) == 144);
    static_assert(offsetof(ObjectConstants, flags) == 160);

    constexpr uint32_t OBJECT_FLAG_METALLIC_GLOSS_MAP = 1;
    constexpr uint32_t OBJECT_FLAG_NORMAL_MAP = 2;

    // ワールド行列（アフィン）の列 0、1、2 を float4 にする。
    inline void StoreAffineColumns(const Matrix4x4& matrix, Float4& column0, Float4& column1, Float4& column2) noexcept
    {
        const auto& m = matrix.m;
        column0 = {m[0][0], m[1][0], m[2][0], m[3][0]};
        column1 = {m[0][1], m[1][1], m[2][1], m[3][1]};
        column2 = {m[0][2], m[1][2], m[2][2], m[3][2]};
    }

    // 一般の 4 x 4 行列の逆行列（余因子展開）。特異なときは単位行列を返す。
    [[nodiscard]] inline Matrix4x4 Invert(const Matrix4x4& matrix) noexcept
    {
        const float* a = &matrix.m[0][0];
        float inv[16];
        inv[0] = a[5] * a[10] * a[15] - a[5] * a[11] * a[14] - a[9] * a[6] * a[15] + a[9] * a[7] * a[14] +
                 a[13] * a[6] * a[11] - a[13] * a[7] * a[10];
        inv[4] = -a[4] * a[10] * a[15] + a[4] * a[11] * a[14] + a[8] * a[6] * a[15] - a[8] * a[7] * a[14] -
                 a[12] * a[6] * a[11] + a[12] * a[7] * a[10];
        inv[8] = a[4] * a[9] * a[15] - a[4] * a[11] * a[13] - a[8] * a[5] * a[15] + a[8] * a[7] * a[13] +
                 a[12] * a[5] * a[11] - a[12] * a[7] * a[9];
        inv[12] = -a[4] * a[9] * a[14] + a[4] * a[10] * a[13] + a[8] * a[5] * a[14] - a[8] * a[6] * a[13] -
                  a[12] * a[5] * a[10] + a[12] * a[6] * a[9];
        inv[1] = -a[1] * a[10] * a[15] + a[1] * a[11] * a[14] + a[9] * a[2] * a[15] - a[9] * a[3] * a[14] -
                 a[13] * a[2] * a[11] + a[13] * a[3] * a[10];
        inv[5] = a[0] * a[10] * a[15] - a[0] * a[11] * a[14] - a[8] * a[2] * a[15] + a[8] * a[3] * a[14] +
                 a[12] * a[2] * a[11] - a[12] * a[3] * a[10];
        inv[9] = -a[0] * a[9] * a[15] + a[0] * a[11] * a[13] + a[8] * a[1] * a[15] - a[8] * a[3] * a[13] -
                 a[12] * a[1] * a[11] + a[12] * a[3] * a[9];
        inv[13] = a[0] * a[9] * a[14] - a[0] * a[10] * a[13] - a[8] * a[1] * a[14] + a[8] * a[2] * a[13] +
                  a[12] * a[1] * a[10] - a[12] * a[2] * a[9];
        inv[2] = a[1] * a[6] * a[15] - a[1] * a[7] * a[14] - a[5] * a[2] * a[15] + a[5] * a[3] * a[14] +
                 a[13] * a[2] * a[7] - a[13] * a[3] * a[6];
        inv[6] = -a[0] * a[6] * a[15] + a[0] * a[7] * a[14] + a[4] * a[2] * a[15] - a[4] * a[3] * a[14] -
                 a[12] * a[2] * a[7] + a[12] * a[3] * a[6];
        inv[10] = a[0] * a[5] * a[15] - a[0] * a[7] * a[13] - a[4] * a[1] * a[15] + a[4] * a[3] * a[13] +
                  a[12] * a[1] * a[7] - a[12] * a[3] * a[5];
        inv[14] = -a[0] * a[5] * a[14] + a[0] * a[6] * a[13] + a[4] * a[1] * a[14] - a[4] * a[2] * a[13] -
                  a[12] * a[1] * a[6] + a[12] * a[2] * a[5];
        inv[3] = -a[1] * a[6] * a[11] + a[1] * a[7] * a[10] + a[5] * a[2] * a[11] - a[5] * a[3] * a[10] -
                 a[9] * a[2] * a[7] + a[9] * a[3] * a[6];
        inv[7] = a[0] * a[6] * a[11] - a[0] * a[7] * a[10] - a[4] * a[2] * a[11] + a[4] * a[3] * a[10] +
                 a[8] * a[2] * a[7] - a[8] * a[3] * a[6];
        inv[11] = -a[0] * a[5] * a[11] + a[0] * a[7] * a[9] + a[4] * a[1] * a[11] - a[4] * a[3] * a[9] -
                  a[8] * a[1] * a[7] + a[8] * a[3] * a[5];
        inv[15] = a[0] * a[5] * a[10] - a[0] * a[6] * a[9] - a[4] * a[1] * a[10] + a[4] * a[2] * a[9] +
                  a[8] * a[1] * a[6] - a[8] * a[2] * a[5];
        const float determinant = a[0] * inv[0] + a[1] * inv[4] + a[2] * inv[8] + a[3] * inv[12];
        if (std::abs(determinant) < 1e-30f)
        {
            return Matrix4x4{};
        }
        const float scale = 1.0f / determinant;
        Matrix4x4 result;
        float* out = &result.m[0][0];
        for (int index = 0; index < 16; ++index)
        {
            out[index] = inv[index] * scale;
        }
        return result;
    }
}
