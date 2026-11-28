// HDR 出力の符号化（FR-PP-07）。入力は nit（cd/m2）の、線形の Rec.709。
// HDR10 は Rec.2020 に直して PQ（SMPTE ST 2084 の逆 EOTF）、scRGB は 1.0 = 80 nit の線形。
#ifndef SD_POST_PROCESS_OUTPUT_ENCODING_HLSLI
#define SD_POST_PROCESS_OUTPUT_ENCODING_HLSLI

static const float SCRGB_NITS_PER_UNIT = 80.0f;
static const float PQ_PEAK_NITS = 10000.0f;

// Rec.709 の原色から Rec.2020 の原色へ（ITU-R BT.2087 の行列）。
float3 Rec709ToRec2020(float3 color)
{
    const float3x3 to_rec2020 = float3x3(0.627404f, 0.329283f, 0.043313f,
                                         0.069097f, 0.919540f, 0.011362f,
                                         0.016391f, 0.088013f, 0.895595f);
    return mul(to_rec2020, color);
}

// ST 2084 の逆 EOTF。nit を 0 〜 1 の符号の値にする。
float3 EncodePq(float3 nits)
{
    const float m1 = 2610.0f / 16384.0f;
    const float m2 = 2523.0f / 4096.0f * 128.0f;
    const float c1 = 3424.0f / 4096.0f;
    const float c2 = 2413.0f / 4096.0f * 32.0f;
    const float c3 = 2392.0f / 4096.0f * 32.0f;
    const float3 y = pow(saturate(nits / PQ_PEAK_NITS), m1);
    return pow((c1 + c2 * y) / (1.0f + c3 * y), m2);
}

float3 EncodeScRgb(float3 nits)
{
    return nits / SCRGB_NITS_PER_UNIT;
}

#endif
