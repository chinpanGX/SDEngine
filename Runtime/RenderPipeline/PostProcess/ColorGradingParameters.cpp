#include "pch.h"
#include "RenderPipeline/PostProcess/ColorGradingParameters.h"

#include <cmath>

#include "Core/Log.h"
#include "RenderPipeline/PostProcess/Overrides/ColorAdjustments.h"
#include "RenderPipeline/PostProcess/Overrides/Tonemapping.h"
#include "RenderPipeline/PostProcess/Overrides/WhiteBalance.h"
#include "RenderPipeline/Volume/VolumeStack.h"

namespace SDEngine::RenderPipeline
{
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

    ColorGradingParameters MakeColorGradingParameters(const VolumeStack& stack)
    {
        ColorGradingParameters result;

        const Tonemapping& tonemapping = stack.Get<Tonemapping>();
        TonemappingMode mode = tonemapping.IsActive() ? tonemapping.mode.value : TonemappingMode::None;
        if (mode == TonemappingMode::AgX)
        {
            static bool warned = false; // 警告は 1 回だけ（FR-PP-07 まで None と同じ）
            if (!warned)
            {
                warned = true;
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
        return result;
    }
}
