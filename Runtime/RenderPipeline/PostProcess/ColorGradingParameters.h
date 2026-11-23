#pragma once

#include <cstdint>

namespace SDEngine::RenderPipeline
{
    class VolumeStack;

    // Color Grading LUT を焼くパラメータ（FR-PP-01）。float と int32 だけでパディングが無いので、
    // バイト列のハッシュで「変わったか」を調べられる。GPU には 11 個の値と LUT の添字、サイズ（13
    // 個）をルート定数で渡す。
    struct ColorGradingParameters
    {
        int32_t tonemapping_mode = 0;
        float lms_balance[3] = {1.0f, 1.0f, 1.0f};
        float post_exposure_scale = 1.0f; // 2^EV。LUT には入れず、Uber が LUT を引く前に掛ける
        float contrast = 1.0f;            // 1 + c / 100
        float color_filter[3] = {1.0f, 1.0f, 1.0f};
        float hue_shift = 0.0f;  // 度 / 360
        float saturation = 1.0f; // 1 + s / 100

        [[nodiscard]] bool operator==(const ColorGradingParameters&) const = default;
    };

    // Temperature と Tint（-100 から 100）から、LMS の係数を求める（Unity の ColorBalanceToLMSCoeffs と同じ式）。
    void ComputeWhiteBalanceCoefficients(float temperature, float tint, float out_lms[3]) noexcept;

    // VolumeStack の Tonemapping、Color Adjustments、White Balance から作る。AgX は None と同じ（警告は 1 回だけ）。
    [[nodiscard]] ColorGradingParameters MakeColorGradingParameters(const VolumeStack& stack, bool& agx_warned);
}
