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

        float AcesRgbToSaturation(Float3 c)
        {
            const float tiny = 1e-10f;
            const float mx = std::max(c.x, std::max(c.y, c.z));
            const float mn = std::min(c.x, std::min(c.y, c.z));
            return (std::max(mx, tiny) - std::max(mn, tiny)) / std::max(mx, 1e-2f);
        }

        float AcesRgbToYc(Float3 c)
        {
            const float chroma = std::sqrt(c.z * (c.z - c.y) + c.y * (c.y - c.x) + c.x * (c.x - c.z));
            return (c.z + c.y + c.x + 1.75f * chroma) / 3.0f;
        }

        float AcesSigmoidShaper(float x)
        {
            const float t = std::max(1.0f - std::abs(x / 2.0f), 0.0f);
            const float sign = x > 0.0f ? 1.0f : (x < 0.0f ? -1.0f : 0.0f);
            return (1.0f + sign * (1.0f - t * t)) / 2.0f;
        }

        float AcesGlowInv(float yc, float gain, float mid)
        {
            if (yc <= (2.0f / 3.0f) * mid)
            {
                return gain;
            }
            if (yc >= 2.0f * mid)
            {
                return 0.0f;
            }
            return gain * (mid / yc - 0.5f);
        }

        float AcesRgbToHue(Float3 c)
        {
            if (c.x == c.y && c.y == c.z)
            {
                return 0.0f;
            }
            const float hue =
                std::atan2(std::sqrt(3.0f) * (c.y - c.z), 2.0f * c.x - c.y - c.z) * (180.0f / 3.14159265f);
            return hue < 0.0f ? hue + 360.0f : hue;
        }

        float AcesCurve(float t)
        {
            return (t * (t + 0.0245786f) - 0.000090537f) / (t * (0.983729f * t + 0.4329510f) + 0.238081f);
        }

        float SmoothStep01(float x)
        {
            const float t = Saturate(x);
            return t * t * (3.0f - 2.0f * t);
        }

        Float3 AcesTonemap(Float3 color)
        {
            Float3 aces = {0.6f * (0.4397010f * color.x + 0.3829780f * color.y + 0.1773350f * color.z),
                           0.6f * (0.0897923f * color.x + 0.8134230f * color.y + 0.0967616f * color.z),
                           0.6f * (0.0175440f * color.x + 0.1115440f * color.y + 0.8707040f * color.z)};
            const float saturation = AcesRgbToSaturation(aces);
            const float s = AcesSigmoidShaper((saturation - 0.4f) / 0.2f);
            const float glow = 1.0f + AcesGlowInv(AcesRgbToYc(aces), 0.05f * s, 0.08f);
            aces = {aces.x * glow, aces.y * glow, aces.z * glow};

            float hue_centered = AcesRgbToHue(aces);
            hue_centered = hue_centered < -180.0f ? hue_centered + 360.0f
                                                  : (hue_centered > 180.0f ? hue_centered - 360.0f : hue_centered);
            const float weight_base = SmoothStep01(1.0f - std::abs(2.0f * hue_centered / 135.0f));
            aces.x += weight_base * weight_base * saturation * (0.03f - aces.x) * (1.0f - 0.82f);

            Float3 cg = {std::max(0.0f, 1.4514393161f * aces.x - 0.2365107469f * aces.y - 0.2149285693f * aces.z),
                         std::max(0.0f, -0.0765537733f * aces.x + 1.1762296998f * aces.y - 0.0996759265f * aces.z),
                         std::max(0.0f, 0.0083161484f * aces.x - 0.0060324498f * aces.y + 0.9977163014f * aces.z)};
            const float luma = 0.2722287f * cg.x + 0.6740818f * cg.y + 0.0536895f * cg.z;
            cg = {luma + (cg.x - luma) * 0.96f, luma + (cg.y - luma) * 0.96f, luma + (cg.z - luma) * 0.96f};
            cg = {AcesCurve(cg.x), AcesCurve(cg.y), AcesCurve(cg.z)};
            return {Saturate(1.70505f * cg.x - 0.62179f * cg.y - 0.08326f * cg.z),
                    Saturate(-0.13026f * cg.x + 1.14080f * cg.y - 0.01055f * cg.z),
                    Saturate(-0.02400f * cg.x - 0.12897f * cg.y + 1.15297f * cg.z)};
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

        c = {std::max(c.x * p.color_filter[0], 0.0f), std::max(c.y * p.color_filter[1], 0.0f),
             std::max(c.z * p.color_filter[2], 0.0f)};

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
