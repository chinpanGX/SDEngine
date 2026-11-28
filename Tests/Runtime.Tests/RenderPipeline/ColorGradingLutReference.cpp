#include "RenderPipeline/ColorGradingLutReference.h"

#include <algorithm>
#include <array>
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

        // 出典: Unity URP の Neutral（Unity SRP Core の Tonemapping.hlsl の NeutralCurve / NeutralTonemap、
        // LutBuilderHdr.shader から呼ぶ式。Hable の Filmic 曲線を白の点で正規化する）。式だけを CPU で書き直した。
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

        // 出典: Unity URP の AcesTonemap（フルでない経路）。Unity Graphics リポジトリの master（URP 6.7 相当。
        // D-SCOPE-03）の Packages/com.unity.render-pipelines.core/ShaderLibrary/Color.hlsl の AcesTonemap と
        // ACES.hlsl、 Universal の LutBuilderHdr.shader（ACEScc のコントラスト、ACEScg で続ける）。当てはめ曲線は
        // Stephen Hill （BakingLab/ACES.hlsl）。シェーダ Tonemapping.hlsli と同じ式を CPU で書き直した。入力は
        // ACEScg（AP1、線形）。
        using Mat3 = std::array<float, 9>;
        constexpr Mat3 AP1_TO_AP0 = {0.6954522414f, 0.1406786965f,  0.1638690622f, 0.0447945634f, 0.8596711185f,
                                     0.0955343182f, -0.0055258826f, 0.0040252103f, 1.0015006723f};
        constexpr Mat3 AP0_TO_AP1 = {1.4514393161f,  -0.2365107469f, -0.2149285693f, -0.0765537733f, 1.1762296998f,
                                     -0.0996759265f, 0.0083161484f,  -0.0060324498f, 0.9977163014f};
        constexpr Mat3 SRGB_TO_AP0 = {0.4397010f, 0.3829780f, 0.1773350f, 0.0897923f, 0.8134230f,
                                      0.0967616f, 0.0175440f, 0.1115440f, 0.8707040f};
        constexpr Mat3 AP1_TO_XYZ = {0.6624541811f, 0.1340042065f,  0.1561876870f, 0.2722287168f, 0.6740817658f,
                                     0.0536895174f, -0.0055746495f, 0.0040607335f, 1.0103391003f};
        constexpr Mat3 XYZ_TO_AP1 = {1.6410233797f, -0.3248032942f, -0.2364246952f, -0.6636628587f, 1.6153315917f,
                                     0.0167563477f, 0.0117218943f,  -0.0082844420f, 0.9883948585f};
        constexpr Mat3 D60_TO_D65 = {0.98722400f, -0.00611327f, 0.01595330f,  -0.00759836f, 1.00186000f,
                                     0.00533002f, 0.00307257f,  -0.00509595f, 1.08168000f};
        constexpr Mat3 XYZ_TO_REC709 = {3.2409699419f, -1.5373831776f, -0.4986107603f, -0.9692436363f, 1.8759675015f,
                                        0.0415550574f, 0.0556300797f,  -0.2039769589f, 1.0569715142f};

        Float3 Mul(const Mat3& m, Float3 v)
        {
            return {m[0] * v.x + m[1] * v.y + m[2] * v.z, m[3] * v.x + m[4] * v.y + m[5] * v.z,
                    m[6] * v.x + m[7] * v.y + m[8] * v.z};
        }

        float AcesY(Float3 c)
        {
            return 0.272229f * c.x + 0.674082f * c.y + 0.0536895f * c.z;
        }

        float LinearToAcescc(float x)
        {
            x = std::clamp(x, 0.0f, 65504.0f);
            return x < 0.00003051757f ? (std::log2(0.00001525878f + x * 0.5f) + 9.72f) / 17.52f
                                      : (std::log2(x) + 9.72f) / 17.52f;
        }

        float AcesccToLinear(float x)
        {
            if (x < -0.3013698630f)
            {
                return (std::exp2(x * 17.52f - 9.72f) - std::exp2(-16.0f)) * 2.0f;
            }
            return std::exp2(std::min(x, (std::log2(65504.0f) + 9.72f) / 17.52f) * 17.52f - 9.72f);
        }

        float AcesRgbToSaturation(Float3 c)
        {
            const float tiny = 1e-4f;
            const float mx = std::max(c.x, std::max(c.y, c.z));
            const float mn = std::min(c.x, std::min(c.y, c.z));
            return (std::max(mx, tiny) - std::max(mn, tiny)) / std::max(mx, 1e-2f);
        }

        float AcesRgbToYc(Float3 c)
        {
            const float chroma = std::sqrt(std::max(c.z * (c.z - c.y) + c.y * (c.y - c.x) + c.x * (c.x - c.z), 0.0f));
            return (c.z + c.y + c.x + 1.75f * chroma) / 3.0f;
        }

        float AcesSigmoidShaper(float x)
        {
            const float t = std::max(1.0f - std::abs(x / 2.0f), 0.0f);
            const float sign = x > 0.0f ? 1.0f : (x < 0.0f ? -1.0f : 0.0f);
            return (1.0f + sign * (1.0f - t * t)) / 2.0f;
        }

        float AcesGlowFwd(float yc, float gain, float mid)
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

        float SmoothStep01(float x)
        {
            const float t = Saturate(x);
            return t * t * (3.0f - 2.0f * t);
        }

        Float3 AcesDarkToDimSurround(Float3 linear_cv)
        {
            const Float3 xyz = Mul(AP1_TO_XYZ, linear_cv);
            const float divisor = std::max(xyz.x + xyz.y + xyz.z, 1e-4f);
            const float x = xyz.x / divisor;
            const float y_small = xyz.y / divisor;
            const float y = std::pow(std::clamp(xyz.y, 0.0f, 65504.0f), 0.9811f);
            const float m = y / std::max(y_small, 1e-4f);
            return Mul(XYZ_TO_AP1, {x * m, y, (1.0f - x - y_small) * m});
        }

        Float3 AcesTonemap(Float3 acescg_in)
        {
            Float3 aces = Mul(AP1_TO_AP0, acescg_in);
            const float saturation = AcesRgbToSaturation(aces);
            const float s = AcesSigmoidShaper((saturation - 0.4f) / 0.2f);
            const float glow = 1.0f + AcesGlowFwd(AcesRgbToYc(aces), 0.05f * s, 0.08f);
            aces = {aces.x * glow, aces.y * glow, aces.z * glow};

            float hue_centered = AcesRgbToHue(aces);
            hue_centered = hue_centered < -180.0f ? hue_centered + 360.0f
                                                  : (hue_centered > 180.0f ? hue_centered - 360.0f : hue_centered);
            float hue_weight = SmoothStep01(1.0f - std::abs(2.0f * hue_centered / 135.0f));
            hue_weight *= hue_weight;
            aces.x += hue_weight * saturation * (0.03f - aces.x) * (1.0f - 0.82f);

            Float3 cg = Mul(AP0_TO_AP1, aces);
            cg = {std::max(cg.x, 0.0f), std::max(cg.y, 0.0f), std::max(cg.z, 0.0f)};
            const float luma = AcesY(cg);
            cg = {luma + (cg.x - luma) * 0.96f, luma + (cg.y - luma) * 0.96f, luma + (cg.z - luma) * 0.96f};

            const float a = 0.0245786f;
            const float b = 0.000090537f;
            const float c = 0.983729f;
            const float d = 0.4329510f;
            const float e = 0.238081f;
            auto fit = [&](float x) { return (x * (x + a) - b) / (x * (c * x + d) + e); };
            Float3 cv = AcesDarkToDimSurround({fit(cg.x), fit(cg.y), fit(cg.z)});
            const float luma2 = AcesY(cv);
            cv = {luma2 + (cv.x - luma2) * 0.93f, luma2 + (cv.y - luma2) * 0.93f, luma2 + (cv.z - luma2) * 0.93f};
            const Float3 rec709 = Mul(XYZ_TO_REC709, Mul(D60_TO_D65, Mul(AP1_TO_XYZ, cv)));
            return {Saturate(rec709.x), Saturate(rec709.y), Saturate(rec709.z)};
        }
    }

    namespace
    {
        using SDEngine::RenderPipeline::ColorGradingParameters;
        namespace Fx = SDEngine::RenderPipeline::ColorGradingEffect;

        float Luma(Float3 c)
        {
            return 0.2126729f * c.x + 0.7151522f * c.y + 0.0721750f * c.z;
        }

        float SmoothStepRange(float a, float b, float x)
        {
            const float t = Saturate((x - a) / (b - a));
            return t * t * (3.0f - 2.0f * t);
        }

        // 焼いたカーブを線形補間で引く（シェーダの FxSampleCurve と同じ）。
        float SampleCurve(const ColorGradingParameters& p, uint32_t row, float x)
        {
            const float position = Saturate(x) * 127.0f;
            const uint32_t i0 = static_cast<uint32_t>(std::floor(position));
            const uint32_t i1 = std::min(i0 + 1, 127u);
            const float f = position - static_cast<float>(i0);
            return p.curves[row][i0] + (p.curves[row][i1] - p.curves[row][i0]) * f;
        }

        float SoftLightChannel(float base, float blend)
        {
            if (blend >= 0.5f)
            {
                return std::sqrt(base) * (2.0f * blend - 1.0f) + 2.0f * base * (1.0f - blend);
            }
            return 2.0f * base * blend + base * base * (1.0f - 2.0f * blend);
        }

        Float3 SplitToning(const ColorGradingParameters& p, Float3 c)
        {
            float g[3] = {std::pow(std::max(c.x, 0.0f), 1.0f / 2.2f), std::pow(std::max(c.y, 0.0f), 1.0f / 2.2f),
                          std::pow(std::max(c.z, 0.0f), 1.0f / 2.2f)};
            const float t = Saturate(Luma({Saturate(g[0]), Saturate(g[1]), Saturate(g[2])}) + p.split_balance);
            for (int i = 0; i < 3; ++i)
            {
                g[i] = SoftLightChannel(g[i], 0.5f + (p.split_shadows[i] - 0.5f) * (1.0f - t));
                g[i] = SoftLightChannel(g[i], 0.5f + (p.split_highlights[i] - 0.5f) * t);
            }
            return {std::pow(std::max(g[0], 0.0f), 2.2f), std::pow(std::max(g[1], 0.0f), 2.2f),
                    std::pow(std::max(g[2], 0.0f), 2.2f)};
        }

        float SignedPow(float x, float e)
        {
            return (x < 0.0f ? -1.0f : (x > 0.0f ? 1.0f : 0.0f)) * std::pow(std::abs(x), e);
        }

        Float3 ApplyTone(const ColorGradingParameters& p, Float3 c)
        {
            if ((p.effect_flags & Fx::SPLIT_TONING) != 0)
            {
                c = SplitToning(p, c);
            }
            if ((p.effect_flags & Fx::CHANNEL_MIXER) != 0)
            {
                const float* m = p.channel_mixer;
                c = {m[0] * c.x + m[1] * c.y + m[2] * c.z, m[3] * c.x + m[4] * c.y + m[5] * c.z,
                     m[6] * c.x + m[7] * c.y + m[8] * c.z};
            }
            if ((p.effect_flags & Fx::SHADOWS_MIDTONES_HIGHLIGHTS) != 0)
            {
                const float luma = Luma(c);
                const float shadows =
                    1.0f - SmoothStepRange(p.smh_limits[0], std::max(p.smh_limits[1], p.smh_limits[0] + 1e-5f), luma);
                const float highlights =
                    SmoothStepRange(p.smh_limits[2], std::max(p.smh_limits[3], p.smh_limits[2] + 1e-5f), luma);
                const float midtones = 1.0f - shadows - highlights;
                float v[3] = {c.x, c.y, c.z};
                for (int i = 0; i < 3; ++i)
                {
                    v[i] *=
                        p.smh_shadows[i] * shadows + p.smh_midtones[i] * midtones + p.smh_highlights[i] * highlights;
                }
                c = {v[0], v[1], v[2]};
            }
            if ((p.effect_flags & Fx::LIFT_GAMMA_GAIN) != 0)
            {
                float v[3] = {c.x, c.y, c.z};
                for (int i = 0; i < 3; ++i)
                {
                    v[i] = SignedPow(v[i] * p.gain[i] + p.lift[i], p.inv_gamma[i]);
                }
                c = {v[0], v[1], v[2]};
            }
            return c;
        }

        Float3 ApplyHsvCurves(const ColorGradingParameters& p, Float3 c)
        {
            if ((p.effect_flags & Fx::HSV_CURVES) == 0)
            {
                return c;
            }
            const float luma = Luma(c);
            Float3 hsv = RgbToHsv(c);
            hsv.x += SampleCurve(p, 4, hsv.x) - 0.5f;
            hsv.x -= std::floor(hsv.x);
            hsv.y *= SampleCurve(p, 5, hsv.x) * 2.0f;
            hsv.y *= SampleCurve(p, 6, hsv.y) * 2.0f;
            hsv.y *= SampleCurve(p, 7, luma) * 2.0f;
            hsv.y = Saturate(hsv.y);
            return HsvToRgb(hsv);
        }

        Float3 ApplyYrgbCurves(const ColorGradingParameters& p, Float3 c)
        {
            if ((p.effect_flags & Fx::YRGB_CURVES) == 0)
            {
                return c;
            }
            float v[3] = {c.x, c.y, c.z};
            for (int i = 0; i < 3; ++i)
            {
                v[i] += SampleCurve(p, 0, v[i]) - Saturate(v[i]);
            }
            for (int i = 0; i < 3; ++i)
            {
                v[i] += SampleCurve(p, 1 + i, v[i]) - Saturate(v[i]);
            }
            return {v[0], v[1], v[2]};
        }
    }

    namespace
    {
        // AgX（FR-PP-07、D-PP-08）。出典: Benjamin Wrensch「Minimal AgX Implementation」（iolite のブログ、
        // 2023 年 1 月）。Tonemapping.hlsli の AgxTonemap と同じ式。
        constexpr Mat3 AGX_INSET = {0.842479062253094f,  0.0784335999999992f, 0.0792237451477643f,
                                    0.0423282422610123f, 0.878468636469772f,  0.0791661274605434f,
                                    0.0423756549057051f, 0.0784336f,          0.879142973793104f};
        constexpr Mat3 AGX_OUTSET = {1.19687900512017f,    -0.0980208811401368f, -0.0990297440797205f,
                                     -0.0528968517574562f, 1.15190312990417f,    -0.0989611768448433f,
                                     -0.0529716355144438f, -0.0980434501171241f, 1.15107367264116f};

        float AgxCurve(float value)
        {
            constexpr float MIN_EV = -12.47393f;
            constexpr float MAX_EV = 4.026069f;
            const float x =
                (std::clamp(std::log2(std::max(value, 1e-10f)), MIN_EV, MAX_EV) - MIN_EV) / (MAX_EV - MIN_EV);
            const float x2 = x * x;
            const float x4 = x2 * x2;
            return 15.5f * x4 * x2 - 40.14f * x4 * x + 31.96f * x4 - 6.868f * x2 * x + 0.4298f * x2 + 0.1191f * x -
                   0.00232f;
        }

        Float3 AgxReference(Float3 c)
        {
            const Float3 inset = Mul(AGX_INSET, c);
            const Float3 display = Mul(AGX_OUTSET, {AgxCurve(inset.x), AgxCurve(inset.y), AgxCurve(inset.z)});
            return {std::pow(Saturate(display.x), 2.2f), std::pow(Saturate(display.y), 2.2f),
                    std::pow(Saturate(display.z), 2.2f)};
        }
    }

    Float3 ColorGradingReference(const SDEngine::RenderPipeline::ColorGradingParameters& p, Float3 log_color)
    {
        Float3 c = Map(log_color, LogCToLinear);
        const Float3 lms = LinearToLms(c);
        c = LmsToLinear({lms.x * p.lms_balance[0], lms.y * p.lms_balance[1], lms.z * p.lms_balance[2]});

        // ACES は ACEScc で、それ以外は LogC でコントラストをかける（URP の LutBuilderHdr）。ACES は ACEScg で続ける。
        const bool aces = p.tonemapping_mode == 2;
        constexpr float ACESCC_MID_GRAY = 0.4135884f;
        const float mid = aces ? ACESCC_MID_GRAY : LOGC_MID_GRAY;
        Float3 log = aces ? Map(Mul(SRGB_TO_AP0, c), LinearToAcescc) : Map(c, LinearToLogC);
        log = {(log.x - mid) * p.contrast + mid, (log.y - mid) * p.contrast + mid, (log.z - mid) * p.contrast + mid};
        c = aces ? Mul(AP0_TO_AP1, Map(log, AcesccToLinear)) : Map(log, LogCToLinear);

        c = {std::max(c.x * p.color_filter[0], 0.0f), std::max(c.y * p.color_filter[1], 0.0f),
             std::max(c.z * p.color_filter[2], 0.0f)};
        c = ApplyTone(p, c);

        if (p.hue_shift != 0.0f)
        {
            Float3 hsv = RgbToHsv(c);
            hsv.x += p.hue_shift;
            hsv.x -= std::floor(hsv.x);
            c = HsvToRgb(hsv);
        }
        c = ApplyHsvCurves(p, c);
        const float luma = 0.2126729f * c.x + 0.7151522f * c.y + 0.0721750f * c.z;
        c = {std::max(luma + (c.x - luma) * p.saturation, 0.0f), std::max(luma + (c.y - luma) * p.saturation, 0.0f),
             std::max(luma + (c.z - luma) * p.saturation, 0.0f)};
        c = ApplyYrgbCurves(p, c);

        switch (p.tonemapping_mode)
        {
        case 1:
            return NeutralTonemap(c);
        case 2:
            return AcesTonemap(c);
        case 3:
            return AgxReference(c);
        case 4:
            return PbrNeutralReference(c);
        default:
            return c;
        }
    }
}
