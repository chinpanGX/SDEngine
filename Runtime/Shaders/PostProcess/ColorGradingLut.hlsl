// Color Grading の LUT を焼く（FR-PP-01、D-PP-02）。32^3 の R16G16B16A16_FLOAT。
// テクセル (x, y, z) は LogC 空間の (R, G, B) = (x, y, z) / (size - 1)。出力は、トーンマップまで済ませた線形の色。
// 順番: LogC から線形、ホワイトバランス（LMS）、コントラスト（LogC）、カラーフィルタ、Split Toning、Channel Mixer、
// Shadows Midtones Highlights、Lift Gamma Gain、色相、HSV のカーブ、彩度、YRGB のカーブ、トーンマップ。
//
// ルート定数（すべて 32 ビット。float はビット列で渡す）:
//   0 出力（RWTexture3D<float4>）の UAV の番号  1 Tonemapping のモード  2-4 LMS の係数
//   5 コントラスト（1 + c/100）  6-8 カラーフィルタ（線形）  9 色相のずれ（度 / 360）
//   10 彩度（1 + s/100）  11 LUT の大きさ  12 効果の値の ByteAddressBuffer の SRV の番号（ColorGrading.hlsli）
// ポストエクスポージャは LUT に入れない（URP と同じく Uber で LUT を引く前に掛ける）。
#include "ColorGrading.hlsli"
#include "ColorSpace.hlsli"
#include "Tonemapping.hlsli"

cbuffer LutConstants : register(b0)
{
    uint output_index;
    int tonemapping_mode;
    float lms_r;
    float lms_g;
    float lms_b;
    float contrast;
    float filter_r;
    float filter_g;
    float filter_b;
    float hue_shift;
    float saturation;
    uint lut_size;
    uint effects_index;
};

// コントラストは、log の符号の上で、18% の灰色の ACEScc の値を軸にして掛ける。
static const float CONTRAST_PIVOT = (log2(0.18f) + 9.72f) / 17.52f;

float3 ContrastLog(float3 log_color)
{
    return (log_color - CONTRAST_PIVOT) * contrast + CONTRAST_PIVOT;
}

float3 GradeColor(float3 log_color)
{
    float3 c = LogCToLinear(log_color);
    c = LmsToLinear(LinearToLms(c) * float3(lms_r, lms_g, lms_b));
    if (tonemapping_mode == 2)
    {
        // ACES は、ここから ACEScg（AP1）で作業する。log の符号は、PostProcessing v1 の LutGen.shader と同じく、
        // ACES2065-1（AP0）の値に ACEScc の式を当てて作る。
        c = mul(AP0_TO_AP1, AcesccToLin(ContrastLog(LinToAcescc(mul(REC709_TO_AP0, c)))));
    }
    else
    {
        c = LogCToLinear(ContrastLog(LinearToLogC(c)));
    }
    c = max(c * float3(filter_r, filter_g, filter_b), 0.0f);
    const ByteAddressBuffer effects = ResourceDescriptorHeap[effects_index];
    c = ApplyColorGradingTone(effects, c);
    if (hue_shift != 0.0f)
    {
        float3 hsv = RgbToHsv(c);
        hsv.x = frac(hsv.x + hue_shift);
        c = HsvToRgb(hsv);
    }
    c = ApplyColorGradingHsvCurves(effects, c);
    const float luma = dot(c, REC709_LUMA);
    c = max(luma + (c - luma) * saturation, 0.0f);
    c = ApplyColorGradingYrgbCurves(effects, c);
    return ApplyTonemap(tonemapping_mode, c);
}

[numthreads(8, 8, 8)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
    if (any(id >= lut_size))
    {
        return;
    }
    RWTexture3D<float4> lut = ResourceDescriptorHeap[output_index];
    const float3 log_color = float3(id) / float(lut_size - 1);
    lut[id] = float4(GradeColor(log_color), 1.0f);
}
