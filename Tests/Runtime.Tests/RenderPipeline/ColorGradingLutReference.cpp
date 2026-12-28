#include "RenderPipeline/ColorGradingLutReference.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "RenderPipeline/PbrNeutralReference.h"

namespace SDEngine::Tests
{
    namespace
    {
        // LogC の定数は colour-science/colour v0.4.6（BSD-3-Clause）の ALEXA Log C の表（SUP 3.x、EI 1000）、
        // LMS の行列は Unity-Technologies/PostProcessing の v1 ブランチ（MIT License）の ColorGrading.cginc の値。
        constexpr float LOGC_CUT = 0.011361f;
        constexpr float LOGC_A = 5.555556f;
        constexpr float LOGC_B = 0.047996f;
        constexpr float LOGC_C = 0.244161f;
        constexpr float LOGC_D = 0.386036f;
        constexpr float LOGC_E = 5.301883f;
        constexpr float LOGC_F = 0.092814f;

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

        float Lerp(float a, float b, float t)
        {
            return a + (b - a) * t;
        }

        Float3 Lerp(float a, Float3 b, float t)
        {
            return {Lerp(a, b.x, t), Lerp(a, b.y, t), Lerp(a, b.z, t)};
        }

        // Neutral。出典: Unity-Technologies/PostProcessing の v1 ブランチ（933df236、MIT License）の
        // Tonemapping.cginc の NeutralCurve と NeutralTonemap、ColorGradingComponent.cs の係数の準備。
        // シェーダは求めた係数を定数で持つ。ここでは、同じ版の既定の設定から係数を求め直す。
        struct NeutralParameters
        {
            float a, b, c, d, e, f, white_level, white_clip;
        };

        NeutralParameters MakeNeutralParameters()
        {
            constexpr float BLACK_IN = 0.02f;
            constexpr float WHITE_IN = 10.0f;
            constexpr float BLACK_OUT = 0.0f;
            constexpr float WHITE_OUT = 10.0f;
            constexpr float SCALE = 20.0f;
            const float black_ratio = (BLACK_IN * SCALE + 1.0f) / (BLACK_OUT * SCALE * 0.5f + 1.0f);
            const float white_ratio = (WHITE_IN / SCALE) / (1.0f - WHITE_OUT / SCALE);
            return {.a = 0.2f,
                    .b = std::max(0.0f, Lerp(0.57f, 0.37f, black_ratio)),
                    .c = Lerp(0.01f, 0.24f, white_ratio),
                    .d = std::max(0.0f, Lerp(0.02f, 0.20f, black_ratio)),
                    .e = 0.02f,
                    .f = 0.30f,
                    .white_level = 5.3f,
                    .white_clip = 10.0f / (SCALE * 0.5f)};
        }

        float NeutralCurve(const NeutralParameters& p, float x)
        {
            return (x * (p.a * x + p.c * p.b) + p.d * p.e) / (x * (p.a * x + p.b) + p.d * p.f) - p.e / p.f;
        }

        Float3 NeutralTonemap(Float3 color)
        {
            static const NeutralParameters PARAMETERS = MakeNeutralParameters();
            const float white_scale = 1.0f / NeutralCurve(PARAMETERS, PARAMETERS.white_level);
            auto channel = [&](float x) {
                return Saturate(NeutralCurve(PARAMETERS, std::max(x, 0.0f) * white_scale) * white_scale /
                                PARAMETERS.white_clip);
            };
            return {channel(color.x), channel(color.y), channel(color.z)};
        }

        // ACES。出典: ampas/aces-dev の v1.0.3 の CTL（A.M.P.A.S. の ACES のライセンス）。トーンスケールの当てはめ式は
        // TheRealMJP/BakingLab（0f66f503、MIT License）の ACES.hlsl、赤の補正の重みは上の PostProcessing v1。
        // シェーダは求めた行列を定数で持つ。ここでは、CTL の色度から行列を求め直す。暗い部屋から薄暗い部屋への
        // 補正は、CTL と同じく XYZ の上で計算する。
        using Mat3 = std::array<float, 9>;
        using Mat3d = std::array<double, 9>;

        struct Chromaticities
        {
            double red[2];
            double green[2];
            double blue[2];
            double white[2];
        };
        constexpr Chromaticities AP0 = {
            {0.73470, 0.26530}, {0.00000, 1.00000}, {0.00010, -0.07700}, {0.32168, 0.33767}};
        constexpr Chromaticities AP1 = {{0.713, 0.293}, {0.165, 0.830}, {0.128, 0.044}, {0.32168, 0.33767}};
        constexpr Chromaticities REC709 = {{0.64, 0.33}, {0.30, 0.60}, {0.15, 0.06}, {0.3127, 0.3290}};
        // 線形 Rec. 709 から ACES2065-1（AP0）への行列だけは、上の PostProcessing v1 の ACES.cginc の sRGB_2_AP0 の値。
        constexpr Mat3 REC709_TO_AP0 = {0.4397010f, 0.3829780f, 0.1773350f, 0.0897923f, 0.8134230f,
                                        0.0967616f, 0.0175440f, 0.1115440f, 0.8707040f};
        constexpr Mat3d BRADFORD = {0.8951, 0.2664, -0.1614, -0.7502, 1.7135, 0.0367, 0.0389, -0.0685, 1.0296};

        Mat3d Multiply(const Mat3d& a, const Mat3d& b)
        {
            Mat3d result{};
            for (size_t row = 0; row < 3; ++row)
            {
                for (size_t column = 0; column < 3; ++column)
                {
                    for (size_t k = 0; k < 3; ++k)
                    {
                        result[row * 3 + column] += a[row * 3 + k] * b[k * 3 + column];
                    }
                }
            }
            return result;
        }

        Mat3d Invert(const Mat3d& m)
        {
            const double determinant = m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) +
                                       m[2] * (m[3] * m[7] - m[4] * m[6]);
            return {(m[4] * m[8] - m[5] * m[7]) / determinant, (m[2] * m[7] - m[1] * m[8]) / determinant,
                    (m[1] * m[5] - m[2] * m[4]) / determinant, (m[5] * m[6] - m[3] * m[8]) / determinant,
                    (m[0] * m[8] - m[2] * m[6]) / determinant, (m[2] * m[3] - m[0] * m[5]) / determinant,
                    (m[3] * m[7] - m[4] * m[6]) / determinant, (m[1] * m[6] - m[0] * m[7]) / determinant,
                    (m[0] * m[4] - m[1] * m[3]) / determinant};
        }

        std::array<double, 3> Transform(const Mat3d& m, const std::array<double, 3>& v)
        {
            return {m[0] * v[0] + m[1] * v[1] + m[2] * v[2], m[3] * v[0] + m[4] * v[1] + m[5] * v[2],
                    m[6] * v[0] + m[7] * v[1] + m[8] * v[2]};
        }

        // 色度 (x, y) の、Y が 1 の XYZ。
        std::array<double, 3> XyToXyz(const double xy[2])
        {
            return {xy[0] / xy[1], 1.0, (1.0 - xy[0] - xy[1]) / xy[1]};
        }

        // 原色の列を、白が (1, 1, 1) になる倍率で伸ばす。
        Mat3d RgbToXyz(const Chromaticities& c)
        {
            const std::array<double, 3> r = XyToXyz(c.red);
            const std::array<double, 3> g = XyToXyz(c.green);
            const std::array<double, 3> b = XyToXyz(c.blue);
            const Mat3d primaries = {r[0], g[0], b[0], r[1], g[1], b[1], r[2], g[2], b[2]};
            const std::array<double, 3> scale = Transform(Invert(primaries), XyToXyz(c.white));
            Mat3d result = primaries;
            for (size_t i = 0; i < 9; ++i)
            {
                result[i] *= scale[i % 3];
            }
            return result;
        }

        Mat3d BradfordAdaptation(const double source_white[2], const double target_white[2])
        {
            const std::array<double, 3> source = Transform(BRADFORD, XyToXyz(source_white));
            const std::array<double, 3> target = Transform(BRADFORD, XyToXyz(target_white));
            const Mat3d gain = {target[0] / source[0], 0.0, 0.0, 0.0, target[1] / source[1], 0.0, 0.0, 0.0,
                                target[2] / source[2]};
            return Multiply(Invert(BRADFORD), Multiply(gain, BRADFORD));
        }

        Mat3 ToFloat(const Mat3d& m)
        {
            Mat3 result{};
            for (size_t i = 0; i < 9; ++i)
            {
                result[i] = static_cast<float>(m[i]);
            }
            return result;
        }

        struct AcesMatrices
        {
            Mat3 ap1_to_ap0;
            Mat3 ap0_to_ap1;
            Mat3 ap1_to_xyz;
            Mat3 xyz_to_ap1;
            Mat3 d60_to_d65;
            Mat3 xyz_to_rec709;
        };

        const AcesMatrices& GetAcesMatrices()
        {
            static const AcesMatrices MATRICES = [] {
                const Mat3d ap0 = RgbToXyz(AP0);
                const Mat3d ap1 = RgbToXyz(AP1);
                const Mat3d rec709 = RgbToXyz(REC709);
                return AcesMatrices{.ap1_to_ap0 = ToFloat(Multiply(Invert(ap0), ap1)),
                                    .ap0_to_ap1 = ToFloat(Multiply(Invert(ap1), ap0)),
                                    .ap1_to_xyz = ToFloat(ap1),
                                    .xyz_to_ap1 = ToFloat(Invert(ap1)),
                                    .d60_to_d65 = ToFloat(BradfordAdaptation(AP0.white, REC709.white)),
                                    .xyz_to_rec709 = ToFloat(Invert(rec709))};
            }();
            return MATRICES;
        }

        Float3 Mul(const Mat3& m, Float3 v)
        {
            return {m[0] * v.x + m[1] * v.y + m[2] * v.z, m[3] * v.x + m[4] * v.y + m[5] * v.z,
                    m[6] * v.x + m[7] * v.y + m[8] * v.z};
        }

        constexpr float HALF_MAX = 65504.0f;

        float LinToAcescc(float in)
        {
            if (in <= 0.0f)
            {
                return -0.3584474886f;
            }
            if (in < std::exp2(-15.0f))
            {
                return (std::log2(std::exp2(-16.0f) + in * 0.5f) + 9.72f) / 17.52f;
            }
            return (std::log2(in) + 9.72f) / 17.52f;
        }

        float AcesccToLin(float in)
        {
            if (in < -0.3013698630f)
            {
                return (std::exp2(in * 17.52f - 9.72f) - std::exp2(-16.0f)) * 2.0f;
            }
            if (in < (std::log2(HALF_MAX) + 9.72f) / 17.52f)
            {
                return std::exp2(in * 17.52f - 9.72f);
            }
            return HALF_MAX;
        }

        float RgbToSaturation(Float3 rgb)
        {
            constexpr float TINY = 1e-10f;
            const float largest = std::max(rgb.x, std::max(rgb.y, rgb.z));
            const float smallest = std::min(rgb.x, std::min(rgb.y, rgb.z));
            return (std::max(largest, TINY) - std::max(smallest, TINY)) / std::max(largest, 1e-2f);
        }

        float RgbToYc(Float3 rgb)
        {
            const float r = rgb.x;
            const float g = rgb.y;
            const float b = rgb.z;
            // 丸めの誤差で、根号の中がわずかに負になることがある。
            const float chroma = std::sqrt(std::max(b * (b - g) + g * (g - r) + r * (r - b), 0.0f));
            return (b + g + r + 1.75f * chroma) / 3.0f;
        }

        float SigmoidShaper(float x)
        {
            const float t = std::max(1.0f - std::abs(x / 2.0f), 0.0f);
            const float sign = x > 0.0f ? 1.0f : (x < 0.0f ? -1.0f : 0.0f);
            return (1.0f + sign * (1.0f - t * t)) / 2.0f;
        }

        float GlowFwd(float yc, float gain, float mid)
        {
            if (yc <= 2.0f / 3.0f * mid)
            {
                return gain;
            }
            if (yc >= 2.0f * mid)
            {
                return 0.0f;
            }
            return gain * (mid / yc - 1.0f / 2.0f);
        }

        // 赤の色相（0 度）を中心にした重み。無彩色は色相が決まらないので、0 にする。
        float RedHueWeight(Float3 rgb)
        {
            constexpr float RED_WIDTH = 135.0f;
            if (rgb.x == rgb.y && rgb.y == rgb.z)
            {
                return 0.0f;
            }
            float hue =
                (180.0f / 3.14159265f) * std::atan2(std::sqrt(3.0f) * (rgb.y - rgb.z), 2.0f * rgb.x - rgb.y - rgb.z);
            if (hue < 0.0f)
            {
                hue += 360.0f;
            }
            const float centered = hue > 180.0f ? hue - 360.0f : hue;
            const float t = Saturate(1.0f - std::abs(2.0f * centered / RED_WIDTH));
            const float smooth = t * t * (3.0f - 2.0f * t);
            return smooth * smooth;
        }

        Float3 DarkSurroundToDimSurround(const AcesMatrices& m, Float3 linear_cv)
        {
            constexpr float DIM_SURROUND_GAMMA = 0.9811f;
            const Float3 xyz = Mul(m.ap1_to_xyz, linear_cv);
            // xyY の x と y を変えずに Y だけをべき乗すると、XYZ の 3 つが同じ比で変わる。当てはめ式は、黒の近くで
            // わずかに負の値を返す。そこでは色度が決まらないので、x と y を作らずに、比を直接掛ける。
            const float ratio = xyz.y > 0.0f ? std::pow(xyz.y, DIM_SURROUND_GAMMA) / xyz.y : 0.0f;
            return Mul(m.xyz_to_ap1, {xyz.x * ratio, xyz.y * ratio, xyz.z * ratio});
        }

        float RrtAndOdtFit(float v)
        {
            const float a = v * (v + 0.0245786f) - 0.000090537f;
            const float b = v * (0.983729f * v + 0.4329510f) + 0.238081f;
            return a / b;
        }

        Float3 AcesTonemap(Float3 acescg)
        {
            constexpr float RRT_SAT_FACTOR = 0.96f;
            constexpr float ODT_SAT_FACTOR = 0.93f;
            const AcesMatrices& m = GetAcesMatrices();
            const Float3 ap1_luma = {m.ap1_to_xyz[3], m.ap1_to_xyz[4], m.ap1_to_xyz[5]};
            auto luminance = [&](Float3 c) { return ap1_luma.x * c.x + ap1_luma.y * c.y + ap1_luma.z * c.z; };

            Float3 aces = Mul(m.ap1_to_ap0, acescg);
            const float saturation = RgbToSaturation(aces);
            const float s = SigmoidShaper((saturation - 0.4f) / 0.2f);
            const float added_glow = 1.0f + GlowFwd(RgbToYc(aces), 0.05f * s, 0.08f);
            aces = {aces.x * added_glow, aces.y * added_glow, aces.z * added_glow};
            aces.x += RedHueWeight(aces) * saturation * (0.03f - aces.x) * (1.0f - 0.82f);

            // 負の値は、PostProcessing v1 と同じく、行列のあとで 0 に収める。
            Float3 rgb = Mul(m.ap0_to_ap1, aces);
            rgb = {std::max(rgb.x, 0.0f), std::max(rgb.y, 0.0f), std::max(rgb.z, 0.0f)};
            rgb = Lerp(luminance(rgb), rgb, RRT_SAT_FACTOR);

            Float3 linear_cv =
                DarkSurroundToDimSurround(m, {RrtAndOdtFit(rgb.x), RrtAndOdtFit(rgb.y), RrtAndOdtFit(rgb.z)});
            linear_cv = Lerp(luminance(linear_cv), linear_cv, ODT_SAT_FACTOR);
            const Float3 rec709 = Mul(m.xyz_to_rec709, Mul(m.d60_to_d65, Mul(m.ap1_to_xyz, linear_cv)));
            return {Saturate(rec709.x), Saturate(rec709.y), Saturate(rec709.z)};
        }
    }

    namespace
    {
        using SDEngine::RenderPipeline::ColorGradingParameters;
        namespace Fx = SDEngine::RenderPipeline::ColorGradingEffect;

        // Rec. 709 の輝度の重み。
        float Luma(Float3 c)
        {
            return 0.2126f * c.x + 0.7152f * c.y + 0.0722f * c.z;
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

        // 出典: W3C Compositing and Blending Level 1 の soft-light（W3C Software and Document License）。
        // cb が下の色、cs が重ねる色。
        float SoftLight(float cb, float cs)
        {
            if (cs <= 0.5f)
            {
                return cb - (1.0f - 2.0f * cs) * cb * (1.0f - cb);
            }
            // W3C の式は、cb が 0.25 以下のときに多項式を使う。ここでは、全部の範囲で平方根にして、式を簡単にした。
            return cb + (2.0f * cs - 1.0f) * (std::sqrt(cb) - cb);
        }

        // 暗い側に shadows、明るい側に highlights の色を、ガンマ 2.2 の符号の上で Soft Light で重ねる。
        Float3 SplitToning(const ColorGradingParameters& p, Float3 c)
        {
            constexpr float GAMMA = 2.2f;
            float encoded[3] = {std::pow(std::max(c.x, 0.0f), 1.0f / GAMMA),
                                std::pow(std::max(c.y, 0.0f), 1.0f / GAMMA),
                                std::pow(std::max(c.z, 0.0f), 1.0f / GAMMA)};
            const float highlight_weight =
                Saturate(Luma({Saturate(encoded[0]), Saturate(encoded[1]), Saturate(encoded[2])}) + p.split_balance);
            for (int i = 0; i < 3; ++i)
            {
                encoded[i] = SoftLight(encoded[i], Lerp(p.split_shadows[i], 0.5f, highlight_weight));
                encoded[i] = SoftLight(encoded[i], Lerp(0.5f, p.split_highlights[i], highlight_weight));
                encoded[i] = std::pow(std::max(encoded[i], 0.0f), GAMMA);
            }
            return {encoded[0], encoded[1], encoded[2]};
        }

        // 輝度で 3 つの領域の重みを作り、領域ごとの色を掛ける。shadows と highlights の重みは、それぞれの範囲の
        // 滑らかな段で独立に求める。midtones は、1 から両方を引いた残り。
        // highlights の範囲が shadows の範囲より暗い側にあると負になるが、負のまま使う。
        Float3 ShadowsMidtonesHighlights(const ColorGradingParameters& p, Float3 c)
        {
            const float luma = Luma(c);
            const float in_shadows =
                1.0f - SmoothStepRange(p.smh_limits[0], std::max(p.smh_limits[1], p.smh_limits[0] + 1e-5f), luma);
            const float in_highlights =
                SmoothStepRange(p.smh_limits[2], std::max(p.smh_limits[3], p.smh_limits[2] + 1e-5f), luma);
            const float in_midtones = 1.0f - in_shadows - in_highlights;
            float v[3] = {c.x, c.y, c.z};
            for (int i = 0; i < 3; ++i)
            {
                v[i] *= p.smh_shadows[i] * in_shadows + p.smh_midtones[i] * in_midtones +
                        p.smh_highlights[i] * in_highlights;
            }
            return {v[0], v[1], v[2]};
        }

        // 出典: OpenColorIO v2.4.2（BSD-3-Clause）の ASC CDL の slope、offset、power。
        // 負の値は、大きさをべき乗して、符号を戻す（このエンジンの形）。
        float SlopeOffsetPower(float value, float slope, float offset, float power)
        {
            const float v = value * slope + offset;
            return std::copysign(std::pow(std::abs(v), power), v);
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
                c = ShadowsMidtonesHighlights(p, c);
            }
            if ((p.effect_flags & Fx::LIFT_GAMMA_GAIN) != 0)
            {
                c = {SlopeOffsetPower(c.x, p.gain[0], p.lift[0], p.inv_gamma[0]),
                     SlopeOffsetPower(c.y, p.gain[1], p.lift[1], p.inv_gamma[1]),
                     SlopeOffsetPower(c.z, p.gain[2], p.lift[2], p.inv_gamma[2])};
            }
            return c;
        }

        // カーブの読み方（0.5 が無変化、1 で彩度が 2 倍）の出典: 上の PostProcessing v1 の ColorGrading.cginc。
        // 上から順に当て、次のカーブは、動かしたあとの色相と彩度で引く。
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

        // 0 から 1 に収めた点でカーブを引き、動いた分だけを足す。Master のあとに、Red、Green、Blue。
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
                v[i] += SampleCurve(p, 1 + static_cast<uint32_t>(i), v[i]) - Saturate(v[i]);
            }
            return {v[0], v[1], v[2]};
        }
    }

    namespace
    {
        // AgX。出典: Benjamin Wrensch「Minimal AgX Implementation」（iolite のブログ、2023-03-25、
        // MIT License）。Tonemapping.hlsli の AgxTonemap と同じ式。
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

        // コントラストは、log の符号の上で、18% の灰色の ACEScc の値を軸にして掛ける。
        // ACES は、ACES2065-1（AP0）の値に ACEScc の式を当てる（PostProcessing v1 の LutGen.shader と同じ）。
        // それ以外は LogC。ACES は、ここから ACEScg で続ける。
        const bool aces = p.tonemapping_mode == 2;
        const float pivot = LinToAcescc(0.18f);
        Float3 log = aces ? Map(Mul(REC709_TO_AP0, c), LinToAcescc) : Map(c, LinearToLogC);
        log = {(log.x - pivot) * p.contrast + pivot, (log.y - pivot) * p.contrast + pivot,
               (log.z - pivot) * p.contrast + pivot};
        c = aces ? Mul(GetAcesMatrices().ap0_to_ap1, Map(log, AcesccToLin)) : Map(log, LogCToLinear);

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
        const float luma = Luma(c);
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
