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
        // カーブの行。キーが無いときの値は、master と rgb が恒等（y = x）、hue、sat、lum が 0.5（無変化）。
        void BakeCurveRow(float (&row)[COLOR_GRADING_CURVE_WIDTH], const Curve& curve, bool identity_when_empty)
        {
            for (uint32_t i = 0; i < COLOR_GRADING_CURVE_WIDTH; ++i)
            {
                const float x = static_cast<float>(i) / static_cast<float>(COLOR_GRADING_CURVE_WIDTH - 1);
                row[i] = curve.keys.empty() ? (identity_when_empty ? x : 0.5f) : AnimationCurve::Evaluate(curve, x);
            }
        }

        // Vector4（rgb と w）から、各成分の「平均からのずれ」を求める。LGG の準備に使う。
        void DeviationFromMean(const Vector4& v, float out[3])
        {
            const float mean = (v.x + v.y + v.z) / 3.0f;
            out[0] = v.x - mean;
            out[1] = v.y - mean;
            out[2] = v.z - mean;
        }
    }

    ColorGradingParameters::ColorGradingParameters() noexcept
    {
        for (uint32_t row = 0; row < COLOR_GRADING_CURVE_ROWS; ++row)
        {
            BakeCurveRow(curves[row], Curve{}, row < 4);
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
            // 平均からのずれを係数にして、w で全体を動かす（Unity の Lift、Gamma、Gain の準備に近い形）。
            float d[3];
            DeviationFromMean(lgg.lift.value, d);
            for (int i = 0; i < 3; ++i)
            {
                result.lift[i] = d[i] * 0.1f + lgg.lift.value.w * 0.5f;
            }
            DeviationFromMean(lgg.gamma.value, d);
            for (int i = 0; i < 3; ++i)
            {
                result.inv_gamma[i] = 1.0f / std::max(1.0f + d[i] * 0.5f + lgg.gamma.value.w, 0.05f);
            }
            DeviationFromMean(lgg.gain.value, d);
            for (int i = 0; i < 3; ++i)
            {
                result.gain[i] = 1.0f + d[i] * 0.5f + lgg.gain.value.w;
            }
            result.effect_flags |= ColorGradingEffect::LIFT_GAMMA_GAIN;
        }

        const ShadowsMidtonesHighlights& smh = stack.Get<ShadowsMidtonesHighlights>();
        if (smh.IsActive())
        {
            const Vector4 tints[3] = {smh.shadows.value, smh.midtones.value, smh.highlights.value};
            float* const outs[3] = {result.smh_shadows, result.smh_midtones, result.smh_highlights};
            for (int k = 0; k < 3; ++k)
            {
                outs[k][0] = tints[k].x + tints[k].w;
                outs[k][1] = tints[k].y + tints[k].w;
                outs[k][2] = tints[k].z + tints[k].w;
            }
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
