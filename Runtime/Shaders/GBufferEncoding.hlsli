// GBuffer の詰め方（D-RND-02）。RenderPipeline/GBufferEncoding.h（CPU 版）と同じ式。
#ifndef GBUFFER_ENCODING_HLSLI
#define GBUFFER_ENCODING_HLSLI

// Material Flags（GBuffer0 の A）のビット。URP の GBufferCommon.hlsl の kMaterialFlag* と同じ割り当て。
// 取得: 2026-11-23、Unity-Technologies/Graphics の master の
// Packages/com.unity.render-pipelines.universal/ShaderLibrary/GBufferCommon.hlsl。
static const uint MATERIAL_FLAG_RECEIVE_SHADOWS_OFF = 1;
static const uint MATERIAL_FLAG_SPECULAR_HIGHLIGHTS_OFF = 2;
static const uint MATERIAL_FLAG_SUBTRACTIVE_MIXED_LIGHTING = 4;
static const uint MATERIAL_FLAG_SPECULAR_SETUP = 8;

static const uint NORMAL_OCT_BITS = 12;
static const uint NORMAL_OCT_MAX = 4095;

float SignNotZero(float value)
{
    return value >= 0.0 ? 1.0 : -1.0;
}

// 単位ベクトルを 24bit（上位 12bit が x、下位 12bit が y）にして、R = 上位 8bit、G = 中位 8bit、B = 下位 8bit の
// 0〜1 に分ける（R8G8B8A8_UNORM の RGB に書く）。
float3 EncodeNormalOct24(float3 normal)
{
    const float sum = abs(normal.x) + abs(normal.y) + abs(normal.z);
    float2 oct = normal.xy / sum;
    if (normal.z < 0.0)
    {
        oct = float2((1.0 - abs(oct.y)) * SignNotZero(oct.x), (1.0 - abs(oct.x)) * SignNotZero(oct.y));
    }
    const float2 unit = saturate(oct * 0.5 + 0.5);
    const uint2 quantized = uint2(round(unit * float(NORMAL_OCT_MAX)));
    const uint packed = (quantized.x << NORMAL_OCT_BITS) | quantized.y;
    return float3(float((packed >> 16) & 255u), float((packed >> 8) & 255u), float(packed & 255u)) / 255.0;
}

float3 DecodeNormalOct24(float3 encoded)
{
    const uint3 bytes = uint3(round(encoded * 255.0));
    const uint packed = (bytes.x << 16) | (bytes.y << 8) | bytes.z;
    float2 oct = float2(packed >> NORMAL_OCT_BITS, packed & NORMAL_OCT_MAX) / float(NORMAL_OCT_MAX) * 2.0 - 1.0;
    const float z = 1.0 - abs(oct.x) - abs(oct.y);
    if (z < 0.0)
    {
        oct = float2((1.0 - abs(oct.y)) * SignNotZero(oct.x), (1.0 - abs(oct.x)) * SignNotZero(oct.y));
    }
    return normalize(float3(oct, z));
}

#endif
