#pragma once

#include <cstdint>

#include "Core/Math.h"

namespace SDEngine::RenderPipeline
{
    // ジッタの列の長さ（Halton 列の先頭 8 点を繰り返す）。
    inline constexpr uint32_t JITTER_SEQUENCE_LENGTH = 8;

    // frame_index のフレームのジッタ（画素の単位。-0.5 から 0.5）。Halton 列（基数 2 と 3）の 1 番目から
    // sequence_length 番目を繰り返す（0 番目の (0, 0) は使わない）。値は radical_inverse - 0.5。
    // sequence_length は 1 以上にする。
    [[nodiscard]] Float2 GetHaltonJitter(uint32_t frame_index,
                                         uint32_t sequence_length = JITTER_SEQUENCE_LENGTH) noexcept;

    // アップスケールするときのジッタの列の長さ。4 * ceil(8 * 出力の面積 / 内部解像度の面積)。
    // 出力の 1 画素に落ちるサンプルは面積の比だけ減るので、その分だけ列を長くする。4 倍にするのは、
    // 出力の 1 画素に落ちるサンプルの位置を増やすため（同じ位置の繰り返しだと、細い線の縁の濃さが粗い段でしか
    // 表せない）。内部解像度の面積が 0 か、出力が内部解像度より大きくなければ JITTER_SEQUENCE_LENGTH。
    [[nodiscard]] uint32_t GetUpscaleJitterSequenceLength(uint32_t input_width, uint32_t input_height,
                                                          uint32_t output_width, uint32_t output_height) noexcept;

    // 射影行列にジッタを掛ける。描いた点の画素の位置（左上が原点、y は下向き）が、ちょうど jitter 画素だけずれる。
    // 行ベクトルの射影（clip = v * P）の x と y の列に、w の列の 2 * jitter / 大きさ 倍を足す（Reverse-Z でも
    // 同じ）。
    [[nodiscard]] Matrix4x4 ApplyJitter(Matrix4x4 projection, Float2 jitter, uint32_t width, uint32_t height) noexcept;
}
