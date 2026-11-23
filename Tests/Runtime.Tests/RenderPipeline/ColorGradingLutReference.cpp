#include "RenderPipeline/ColorGradingLutReference.h"

#include <algorithm>
#include <cmath>

#include "RenderPipeline/PbrNeutralReference.h"

namespace SDEngine::Tests
{
    namespace
    {
        constexpr float LOGC_CUT = 0.011361f;
        constexpr float LOGC_A = 5.555556f;
        constexpr float LOGC_B = 0.047996f;
        constexpr float LOGC_C = 0.244161f;
        constexpr float LOGC_D = 0.386036f;
        constexpr float LOGC_E = 5.301883f;
        constexpr float LOGC_F = 0.092814f;
        constexpr float LOGC_MID_GRAY = 0.4135884f;

        float LinearToLogC(float x)
        {
            return x > LOGC_CUT ? LOGC_C * std::log10(LOGC_A * x + LOGC_B) + LOGC_D : LOGC_E * x + LOGC_F;
        }

        float LogCToLinear(float x)
        {
            return x > LOGC_E * LOGC_CUT + LOGC_F ? (std::pow(10.0f, (x - LOGC_D) / LOGC_C) - LOGC_B) / LOGC_A
                                                  : (x - LOGC_F) / LOGC_E;
        }

        float Saturate(float x)
        {
            return std::clamp(x, 0.0f, 1.0f);
        }

        Float3 Map(Float3 c, float (*function)(float))
        {
            return {function(c.x), function(c.y), function(c.z)};
        }

        Float3 LinearToLms(Float3 c)
        {
            return {3.90405e-1f * c.x + 5.49941e-1f * c.y + 8.92632e-3f * c.z,
                    7.08416e-2f * c.x + 9.63172e-1f * c.y + 1.35775e-3f * c.z,
                    2.31082e-2f * c.x + 1.28021e-1f * c.y + 9.36245e-1f * c.z};
        }

        Float3 LmsToLinear(Float3 c)
        {
            return {2.85847f * c.x - 1.62879f * c.y - 2.48910e-2f * c.z,
                    -2.10182e-1f * c.x + 1.15820f * c.y + 3.24281e-4f * c.z,
                    -4.18120e-2f * c.x - 1.18169e-1f * c.y + 1.06867f * c.z};
        }

        Float3 RgbToHsv(Float3 c)
        {
            const float mx = std::max(c.x, std::max(c.y, c.z));
            const float mn = std::min(c.x, std::min(c.y, c.z));
            const float d = mx - mn;
            float h = 0.0f;
            if (d > 1e-10f)
            {
                if (mx == c.x)
                {
                    h = std::fmod((c.y - c.z) / d, 6.0f);
                }
                else if (mx == c.y)
                {
                    h = (c.z - c.x) / d + 2.0f;
                }
                else
                {
                    h = (c.x - c.y) / d + 4.0f;
                }
                h /= 6.0f;
                if (h < 0.0f)
                {
                    h += 1.0f;
                }
            }
            return {h, mx > 0.0f ? d / mx : 0.0f, mx};
        }

        Float3 HsvToRgb(Float3 c)
        {
            const float k = c.x * 6.0f;
            const float r = Saturate(std::abs(k - 3.0f) - 1.0f);
            const float g = Saturate(2.0f - std::abs(k - 2.0f));
            const float b = Saturate(2.0f - std::abs(k - 4.0f));
            return {((r - 1.0f) * c.y + 1.0f) * c.z, ((g - 1.0f) * c.y + 1.0f) * c.z, ((b - 1.0f) * c.y + 1.0f) * c.z};
        }

        float NeutralCurve(float x)
        {
            const float a = 0.2f;
            const float b = 0.29f;
            const float c = 0.24f;
            const float d = 0.272f;
            const float e = 0.02f;
            const float f = 0.3f;
            return (x * (a * x + c * b) + d * e) / (x * (a * x + b) + d * f) - e / f;
        }

        Float3 NeutralTonemap(Float3 x)
        {
            const float white_scale = 1.0f / NeutralCurve(5.3f);
            return {Saturate(NeutralCurve(x.x * white_scale) * white_scale),
                    Saturate(NeutralCurve(x.y * white_scale) * white_scale),
                    Saturate(NeutralCurve(x.z * white_scale) * white_scale)};
        }

        float AcesCurve(float t)
        {
            return (t * (t + 0.0245786f) - 0.000090537f) / (t * (0.983729f * t + 0.4329510f) + 0.238081f);
        }

        Float3 AcesTonemap(Float3 c)
        {
            Float3 v = {0.59719f * c.x + 0.35458f * c.y + 0.04823f * c.z,
                        0.07600f * c.x + 0.90834f * c.y + 0.01566f * c.z,
                        0.02840f * c.x + 0.13383f * c.y + 0.83777f * c.z};
            v = {AcesCurve(v.x), AcesCurve(v.y), AcesCurve(v.z)};
            return {Saturate(1.60475f * v.x - 0.53108f * v.y - 0.07367f * v.z),
                    Saturate(-0.10208f * v.x + 1.10813f * v.y - 0.00605f * v.z),
                    Saturate(-0.00327f * v.x - 0.07276f * v.y + 1.07602f * v.z)};
        }
    }

    Float3 ColorGradingReference(const SDEngine::RenderPipeline::ColorGradingParameters& p, Float3 log_color)
    {
        Float3 c = Map(log_color, LogCToLinear);
        const Float3 lms = LinearToLms(c);
        c = LmsToLinear({lms.x * p.lms_balance[0], lms.y * p.lms_balance[1], lms.z * p.lms_balance[2]});

        Float3 log = Map(c, LinearToLogC);
        log = {(log.x - LOGC_MID_GRAY) * p.contrast + LOGC_MID_GRAY,
               (log.y - LOGC_MID_GRAY) * p.contrast + LOGC_MID_GRAY,
               (log.z - LOGC_MID_GRAY) * p.contrast + LOGC_MID_GRAY};
        c = Map(log, LogCToLinear);

        c = {std::max(c.x * p.color_filter[0] * p.post_exposure_scale, 0.0f),
             std::max(c.y * p.color_filter[1] * p.post_exposure_scale, 0.0f),
             std::max(c.z * p.color_filter[2] * p.post_exposure_scale, 0.0f)};

        if (p.hue_shift != 0.0f)
        {
            Float3 hsv = RgbToHsv(c);
            hsv.x += p.hue_shift;
            hsv.x -= std::floor(hsv.x);
            c = HsvToRgb(hsv);
        }
        const float luma = 0.2126729f * c.x + 0.7151522f * c.y + 0.0721750f * c.z;
        c = {std::max(luma + (c.x - luma) * p.saturation, 0.0f), std::max(luma + (c.y - luma) * p.saturation, 0.0f),
             std::max(luma + (c.z - luma) * p.saturation, 0.0f)};

        switch (p.tonemapping_mode)
        {
        case 1:
            return NeutralTonemap(c);
        case 2:
            return AcesTonemap(c);
        case 4:
            return PbrNeutralReference(c);
        default:
            return c;
        }
    }
}
