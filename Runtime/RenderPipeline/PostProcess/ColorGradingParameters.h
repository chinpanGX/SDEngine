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

        // FR-PP-04 の効果。effect_flags の立っているものだけ GPU が計算する。値の既定は恒等。
        uint32_t effect_flags = 0;
        float split_shadows[3] = {0.5f, 0.5f, 0.5f}; // Split Toning（ガンマ空間の色。0.5 が無変化）
        float split_highlights[3] = {0.5f, 0.5f, 0.5f};
        float split_balance = 0.0f;                                                      // -1 から 1
        float channel_mixer[9] = {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f}; // 行が出力の R、G、B
        float lift[3] = {0.0f, 0.0f, 0.0f};                                              // c * gain + lift
        float inv_gamma[3] = {1.0f, 1.0f, 1.0f};                                         // pow(c, inv_gamma)
        float gain[3] = {1.0f, 1.0f, 1.0f};
        float smh_shadows[3] = {1.0f, 1.0f, 1.0f};
        float smh_midtones[3] = {1.0f, 1.0f, 1.0f};
        float smh_highlights[3] = {1.0f, 1.0f, 1.0f};
        float smh_limits[4] = {0.0f, 0.3f, 0.55f, 1.0f}; // shadows の始まりと終わり、highlights の始まりと終わり
        // 焼いたカーブ。行は master、red、green、blue、hue vs hue、hue vs sat、sat vs sat、lum vs sat。
        float curves[8][128];

        ColorGradingParameters() noexcept;

        [[nodiscard]] bool operator==(const ColorGradingParameters&) const = default;
    };

    // 効果のフラグ（effect_flags のビット）。
    namespace ColorGradingEffect
    {
        constexpr uint32_t CHANNEL_MIXER = 1u << 0;
        constexpr uint32_t LIFT_GAMMA_GAIN = 1u << 1;
        constexpr uint32_t SHADOWS_MIDTONES_HIGHLIGHTS = 1u << 2;
        constexpr uint32_t SPLIT_TONING = 1u << 3;
        constexpr uint32_t HSV_CURVES = 1u << 4;
        constexpr uint32_t YRGB_CURVES = 1u << 5;
    }

    constexpr uint32_t COLOR_GRADING_CURVE_WIDTH = 128;
    constexpr uint32_t COLOR_GRADING_CURVE_ROWS = 8;
    // GPU に渡す効果の float の数（先頭 40 語がパラメータ、そのあとにカーブ 8 x 128）。
    constexpr uint32_t COLOR_GRADING_EFFECT_HEADER_WORDS = 40;
    constexpr uint32_t COLOR_GRADING_EFFECT_WORDS =
        COLOR_GRADING_EFFECT_HEADER_WORDS + COLOR_GRADING_CURVE_ROWS * COLOR_GRADING_CURVE_WIDTH;

    // 効果の値を、ColorGrading.hlsli が読む並びの 32 ビット語に詰める（ColorGradingLut が Upload バッファへ書く）。
    void PackColorGradingEffects(const ColorGradingParameters& parameters,
                                 uint32_t out_words[COLOR_GRADING_EFFECT_WORDS]) noexcept;

    // Temperature と Tint（-100 から 100）から、LMS の係数を求める（Unity の ColorBalanceToLMSCoeffs と同じ式）。
    void ComputeWhiteBalanceCoefficients(float temperature, float tint, float out_lms[3]) noexcept;

    // VolumeStack の Tonemapping、Color Adjustments、White Balance から作る。AgX は None と同じ（警告は 1 回だけ）。
    [[nodiscard]] ColorGradingParameters MakeColorGradingParameters(const VolumeStack& stack, bool& agx_warned);
}
