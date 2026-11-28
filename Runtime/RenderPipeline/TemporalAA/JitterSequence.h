#pragma once

#include <cstdint>

#include "Core/Math.h"

namespace SDEngine::RenderPipeline
{
    // ジッタの列の長さ（Halton 列の先頭 8 点を繰り返す。FR-RND-06 の決めたこと）。
    inline constexpr uint32_t JITTER_SEQUENCE_LENGTH = 8;

    // frame_index のフレームのジッタ（画素の単位。-0.5 から 0.5）。Halton 列（基数 2 と 3）の 1 番目から 8 番目を
    // 繰り返す（0 番目の (0, 0) は使わない）。値は radical_inverse - 0.5。
    [[nodiscard]] Float2 GetHaltonJitter(uint32_t frame_index) noexcept;

    // 射影行列にジッタを掛ける。描いた点の画素の位置（左上が原点、y は下向き）が、ちょうど jitter 画素だけずれる。
    // 行ベクトルの射影（clip = v * P）の x と y の列に、w の列の 2 * jitter / 大きさ 倍を足す（Reverse-Z でも
    // 同じ。D-CNV-02）。
    [[nodiscard]] Matrix4x4 ApplyJitter(Matrix4x4 projection, Float2 jitter, uint32_t width, uint32_t height) noexcept;
}
