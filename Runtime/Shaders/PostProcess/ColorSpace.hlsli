// Color Grading 用の色空間の関数（FR-PP-01）。LogC は ARRI LogC3（EI 1000）。CPU 参照は
// Tests/Runtime.Tests/RenderPipeline/ColorGradingLutReference.cpp にあり、式を揃える。
// LogC の定数の出典: colour-science/colour v0.4.6（BSD-3-Clause）の ALEXA Log C の表（SUP 3.x、EI 1000、
// Linear Scene Exposure Factor）。線形 Rec. 709 と CAT02 の LMS の間の行列の出典: Unity-Technologies/PostProcessing の
// v1 ブランチ（933df236、MIT License）の ColorGrading.cginc。
#ifndef SDENGINE_COLOR_SPACE_HLSLI
#define SDENGINE_COLOR_SPACE_HLSLI

static const float LOGC_CUT = 0.011361f;
static const float LOGC_A = 5.555556f;
static const float LOGC_B = 0.047996f;
static const float LOGC_C = 0.244161f;
static const float LOGC_D = 0.386036f;
static const float LOGC_E = 5.301883f;
static const float LOGC_F = 0.092814f;
static const float LOGC_MID_GRAY = 0.4135884f;

float LinearToLogC1(float x)
{
    return x > LOGC_CUT ? LOGC_C * log10(LOGC_A * x + LOGC_B) + LOGC_D : LOGC_E * x + LOGC_F;
}

float LogCToLinear1(float x)
{
    return x > LOGC_E * LOGC_CUT + LOGC_F ? (pow(10.0f, (x - LOGC_D) / LOGC_C) - LOGC_B) / LOGC_A
                                          : (x - LOGC_F) / LOGC_E;
}

float3 LinearToLogC(float3 x)
{
    return float3(LinearToLogC1(x.r), LinearToLogC1(x.g), LinearToLogC1(x.b));
}

float3 LogCToLinear(float3 x)
{
    return float3(LogCToLinear1(x.r), LogCToLinear1(x.g), LogCToLinear1(x.b));
}

float3 LinearToLms(float3 c)
{
    return float3(dot(float3(3.90405e-1f, 5.49941e-1f, 8.92632e-3f), c),
                  dot(float3(7.08416e-2f, 9.63172e-1f, 1.35775e-3f), c),
                  dot(float3(2.31082e-2f, 1.28021e-1f, 9.36245e-1f), c));
}

float3 LmsToLinear(float3 c)
{
    return float3(dot(float3(2.85847f, -1.62879f, -2.48910e-2f), c),
                  dot(float3(-2.10182e-1f, 1.15820f, 3.24281e-4f), c),
                  dot(float3(-4.18120e-2f, -1.18169e-1f, 1.06867f), c));
}

float3 RgbToHsv(float3 c)
{
    const float mx = max(c.r, max(c.g, c.b));
    const float mn = min(c.r, min(c.g, c.b));
    const float d = mx - mn;
    float h = 0.0f;
    if (d > 1e-10f)
    {
        if (mx == c.r)
        {
            h = fmod((c.g - c.b) / d, 6.0f);
        }
        else if (mx == c.g)
        {
            h = (c.b - c.r) / d + 2.0f;
        }
        else
        {
            h = (c.r - c.g) / d + 4.0f;
        }
        h /= 6.0f;
        if (h < 0.0f)
        {
            h += 1.0f;
        }
    }
    return float3(h, mx > 0.0f ? d / mx : 0.0f, mx);
}

float3 HsvToRgb(float3 c)
{
    const float k = c.x * 6.0f;
    const float3 rgb = saturate(float3(abs(k - 3.0f) - 1.0f, 2.0f - abs(k - 2.0f), 2.0f - abs(k - 4.0f)));
    return ((rgb - 1.0f) * c.y + 1.0f) * c.z;
}

#endif
