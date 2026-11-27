#include "pch.h"
#include "RenderPipeline/PostProcess/ColorGradingParameters.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "Core/Log.h"
#include "RenderPipeline/PostProcess/Overrides/ChannelMixer.h"
#include "RenderPipeline/PostProcess/Overrides/ColorAdjustments.h"
#include "RenderPipeline/PostProcess/Overrides/ColorCurves.h"
#include "RenderPipeline/PostProcess/Overrides/LiftGammaGain.h"
#include "RenderPipeline/PostProcess/Overrides/ShadowsMidtonesHighlights.h"
#include "RenderPipeline/PostProcess/Overrides/SplitToning.h"
#include "RenderPipeline/PostProcess/Overrides/Tonemapping.h"
#include "RenderPipeline/PostProcess/Overrides/WhiteBalance.h"
#include "RenderPipeline/Volume/AnimationCurve.h"
#include "RenderPipeline/Volume/VolumeStack.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        // キーが無いカーブの行。master と rgb が恒等（y = x）、hue、sat、lum が 0.5（無変化）。
        // 毎フレームの既定値の用意で Curve（std::vector）を作らない（ヒープ確保 0。NFR-11、D-ENG-37）。
        void BakeEmptyCurveRow(float (&row)[COLOR_GRADING_CURVE_WIDTH], bool identity) noexcept
        {
            for (uint32_t i = 0; i < COLOR_GRADING_CURVE_WIDTH; ++i)
            {
                row[i] = identity ? static_cast<float>(i) / static_cast<float>(COLOR_GRADING_CURVE_WIDTH - 1) : 0.5f;
            }
        }

        // カーブの行。キーが無いときの値は、BakeEmptyCurveRow と同じ。
        void BakeCurveRow(float (&row)[COLOR_GRADING_CURVE_WIDTH], const Curve& curve, bool identity_when_empty)
        {
            if (curve.keys.empty())
            {
                BakeEmptyCurveRow(row, identity_when_empty);
                return;
            }
            for (uint32_t i = 0; i < COLOR_GRADING_CURVE_WIDTH; ++i)
            {
                const float x = static_cast<float>(i) / static_cast<float>(COLOR_GRADING_CURVE_WIDTH - 1);
                row[i] = AnimationCurve::Evaluate(curve, x);
            }
        }

        // 出典（Lift、Gamma、Gain、Shadows、Midtones、Highlights の準備は URP と同じ式）:
        // https://github.com/Unity-Technologies/Graphics/blob/master/Packages/com.unity.render-pipelines.core/Runtime/Utilities/ColorUtils.cs
        // （ColorUtils.PrepareLiftGammaGain、ColorUtils.PrepareShadowsMidtonesHighlights）。
        // 式を使う側は
        // https://github.com/Unity-Technologies/Graphics/blob/master/Packages/com.unity.render-pipelines.universal/Shaders/PostProcessing/LutBuilderHdr.shader
        // （ColorGrade）と ColorGrading.hlsli。

        // Mathf.GammaToLinearSpace（sRGB の逆 EOTF）。
        float GammaToLinear(float v)
        {
            if (v <= 0.04045f)
            {
                return v / 12.92f;
            }
            return std::pow((v + 0.055f) / 1.055f, 2.4f);
        }

        float Luma(const float c[3])
        {
            return c[0] * 0.2126729f + c[1] * 0.7151522f + c[2] * 0.072175f;
        }

        // URP の PrepareLiftGammaGain の 1 つ分。scale は lift が 0.15、gamma と gain が 0.8。
        // 戻りは rgb（lift と gain は足す値と掛ける値、gamma は逆数にする前の値）。
        void PrepareTrackball(const Vector4& in, float scale, float out[3])
        {
            out[0] = GammaToLinear(in.x) * scale;
            out[1] = GammaToLinear(in.y) * scale;
            out[2] = GammaToLinear(in.z) * scale;
            const float lum = Luma(out);
            for (int i = 0; i < 3; ++i)
            {
                out[i] -= lum;
            }
        }

        // URP の PrepareShadowsMidtonesHighlights の 1 つ分。w が負なら 1 倍、0 以上なら 4 倍で足す。
        void PrepareSmh(const Vector4& in, float out[3])
        {
            const float weight = in.w * (in.w < 0.0f ? 1.0f : 4.0f);
            out[0] = std::max(GammaToLinear(in.x) + weight, 0.0f);
            out[1] = std::max(GammaToLinear(in.y) + weight, 0.0f);
            out[2] = std::max(GammaToLinear(in.z) + weight, 0.0f);
        }
    }

    ColorGradingParameters::ColorGradingParameters() noexcept
    {
        for (uint32_t row = 0; row < COLOR_GRADING_CURVE_ROWS; ++row)
        {
            BakeEmptyCurveRow(curves[row], row < 4);
        }
    }

    void PackColorGradingEffects(const ColorGradingParameters& p, uint32_t out[COLOR_GRADING_EFFECT_WORDS]) noexcept
    {
        std::memset(out, 0, COLOR_GRADING_EFFECT_WORDS * sizeof(uint32_t));
        float* f = reinterpret_cast<float*>(out);
        out[0] = p.effect_flags;
        std::memcpy(f + 1, p.split_shadows, sizeof(float) * 3);
        std::memcpy(f + 4, p.split_highlights, sizeof(float) * 3);
        f[7] = p.split_balance;
        std::memcpy(f + 8, p.channel_mixer, sizeof(float) * 9);
        std::memcpy(f + 17, p.lift, sizeof(float) * 3);
        std::memcpy(f + 20, p.inv_gamma, sizeof(float) * 3);
        std::memcpy(f + 23, p.gain, sizeof(float) * 3);
        std::memcpy(f + 26, p.smh_shadows, sizeof(float) * 3);
        std::memcpy(f + 29, p.smh_midtones, sizeof(float) * 3);
        std::memcpy(f + 32, p.smh_highlights, sizeof(float) * 3);
        std::memcpy(f + 35, p.smh_limits, sizeof(float) * 4);
        std::memcpy(f + COLOR_GRADING_EFFECT_HEADER_WORDS, p.curves, sizeof(p.curves));
    }

    void ComputeWhiteBalanceCoefficients(float temperature, float tint, float out_lms[3]) noexcept
    {
        const float t1 = temperature / 65.0f;
        const float t2 = tint / 65.0f;
        const float x = 0.31271f - t1 * (t1 < 0.0f ? 0.1f : 0.05f);
        const float y = (2.87f * x - 3.0f * x * x - 0.27509507f) + t2 * 0.05f;
        const float big_x = x / y;
        const float big_z = (1.0f - x - y) / y;
        const float l = 0.7328f * big_x + 0.4296f - 0.1624f * big_z;
        const float m = -0.7036f * big_x + 1.6975f + 0.0061f * big_z;
        const float s = 0.0030f * big_x + 0.0136f + 0.9834f * big_z;
        out_lms[0] = 0.949237f / l;
        out_lms[1] = 1.03542f / m;
        out_lms[2] = 1.08728f / s;
    }

    ColorGradingParameters MakeColorGradingParameters(const VolumeStack& stack, bool& agx_warned)
    {
        ColorGradingParameters result;

        const Tonemapping& tonemapping = stack.Get<Tonemapping>();
        TonemappingMode mode = tonemapping.IsActive() ? tonemapping.mode.value : TonemappingMode::None;
        if (mode == TonemappingMode::AgX)
        {
            if (!agx_warned) // 警告は呼び出し側が持つフラグで 1 回だけ（FR-PP-07 まで None と同じ）
            {
                agx_warned = true;
                LogWarning("Tonemapping の AgX は未実装（FR-PP-07）。None として扱う");
            }
            mode = TonemappingMode::None;
        }
        result.tonemapping_mode = static_cast<int32_t>(mode);

        const WhiteBalance& white_balance = stack.Get<WhiteBalance>();
        if (white_balance.IsActive())
        {
            ComputeWhiteBalanceCoefficients(white_balance.temperature.value, white_balance.tint.value,
                                            result.lms_balance);
        }

        const ColorAdjustments& adjustments = stack.Get<ColorAdjustments>();
        if (adjustments.IsActive())
        {
            result.post_exposure_scale = std::exp2(adjustments.post_exposure.value);
            result.contrast = 1.0f + adjustments.contrast.value / 100.0f;
            const Color filter = adjustments.color_filter.value;
            result.color_filter[0] = filter.r;
            result.color_filter[1] = filter.g;
            result.color_filter[2] = filter.b;
            result.hue_shift = adjustments.hue_shift.value / 360.0f;
            result.saturation = 1.0f + adjustments.saturation.value / 100.0f;
        }

        const ChannelMixer& mixer = stack.Get<ChannelMixer>();
        if (mixer.IsActive())
        {
            const float values[9] = {
                mixer.red_out_red_in.value,   mixer.red_out_green_in.value,   mixer.red_out_blue_in.value,
                mixer.green_out_red_in.value, mixer.green_out_green_in.value, mixer.green_out_blue_in.value,
                mixer.blue_out_red_in.value,  mixer.blue_out_green_in.value,  mixer.blue_out_blue_in.value};
            for (int i = 0; i < 9; ++i)
            {
                result.channel_mixer[i] = values[i] / 100.0f;
            }
            result.effect_flags |= ColorGradingEffect::CHANNEL_MIXER;
        }

        const LiftGammaGain& lgg = stack.Get<LiftGammaGain>();
        if (lgg.IsActive())
        {
            // URP の PrepareLiftGammaGain と同じ式（出典は上のコメント）。
            float t[3];
            PrepareTrackball(lgg.lift.value, 0.15f, t);
            for (int i = 0; i < 3; ++i)
            {
                result.lift[i] = t[i] + lgg.lift.value.w;
            }
            PrepareTrackball(lgg.gamma.value, 0.8f, t);
            for (int i = 0; i < 3; ++i)
            {
                result.inv_gamma[i] = 1.0f / std::max(t[i] + lgg.gamma.value.w + 1.0f, 1e-3f);
            }
            PrepareTrackball(lgg.gain.value, 0.8f, t);
            for (int i = 0; i < 3; ++i)
            {
                result.gain[i] = t[i] + lgg.gain.value.w + 1.0f;
            }
            result.effect_flags |= ColorGradingEffect::LIFT_GAMMA_GAIN;
        }

        const ShadowsMidtonesHighlights& smh = stack.Get<ShadowsMidtonesHighlights>();
        if (smh.IsActive())
        {
            PrepareSmh(smh.shadows.value, result.smh_shadows);
            PrepareSmh(smh.midtones.value, result.smh_midtones);
            PrepareSmh(smh.highlights.value, result.smh_highlights);
            result.smh_limits[0] = smh.shadows_start.value;
            result.smh_limits[1] = smh.shadows_end.value;
            result.smh_limits[2] = smh.highlights_start.value;
            result.smh_limits[3] = smh.highlights_end.value;
            result.effect_flags |= ColorGradingEffect::SHADOWS_MIDTONES_HIGHLIGHTS;
        }

        const SplitToning& split = stack.Get<SplitToning>();
        if (split.IsActive())
        {
            const Color s = split.shadows.value;
            const Color h = split.highlights.value;
            result.split_shadows[0] = s.r;
            result.split_shadows[1] = s.g;
            result.split_shadows[2] = s.b;
            result.split_highlights[0] = h.r;
            result.split_highlights[1] = h.g;
            result.split_highlights[2] = h.b;
            result.split_balance = split.balance.value / 100.0f;
            result.effect_flags |= ColorGradingEffect::SPLIT_TONING;
        }

        const ColorCurves& curves = stack.Get<ColorCurves>();
        if (curves.IsActive())
        {
            const CurveParameter* const rows[8] = {&curves.master,     &curves.red,        &curves.green,
                                                   &curves.blue,       &curves.hue_vs_hue, &curves.hue_vs_sat,
                                                   &curves.sat_vs_sat, &curves.lum_vs_sat};
            for (uint32_t row = 0; row < COLOR_GRADING_CURVE_ROWS; ++row)
            {
                BakeCurveRow(result.curves[row], rows[row]->value, row < 4);
            }
            result.effect_flags |= ColorGradingEffect::YRGB_CURVES | ColorGradingEffect::HSV_CURVES;
        }
        return result;
    }
}
