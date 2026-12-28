// GBuffer の詰め方。RenderPipeline/GBufferEncoding.h（CPU 版）と同じ式。
#ifndef GBUFFER_ENCODING_HLSLI
#define GBUFFER_ENCODING_HLSLI

// Material Flags（GBuffer0 の A）のビット。URP の GBufferCommon.hlsl の kMaterialFlag* と同じ割り当て。
// 取得: 2026-11-23、Unity-Technologies/Graphics の master の
// Packages/com.unity.render-pipelines.universal/ShaderLibrary/GBufferCommon.hlsl。
static const uint MATERIAL_FLAG_RECEIVE_SHADOWS_OFF = 1;
static const uint MATERIAL_FLAG_SPECULAR_HIGHLIGHTS_OFF = 2;
static const uint MATERIAL_FLAG_SUBTRACTIVE_MIXED_LIGHTING = 4;
static const uint MATERIAL_FLAG_SPECULAR_SETUP = 8;

// 法線は、八面体の写像で 2 つの値にする。単位ベクトルを |x| + |y| + |z| で割ると八面体の面に乗り、上半分（z >= 0）は
// xy がそのまま菱形 |x| + |y| <= 1 に入る。下半分は、菱形の外の 4 つの三角形へ折り返す（菱形の辺で鏡に映す）。
// 戻すときは z = 1 - |x| - |y| で、z が負なら同じ折り返しをもう一度行う（折り返しは、2 回で元に戻る）。
// 写像の出典: Cigolle ほか 2014 "A Survey of Efficient Representations for Independent Unit Vectors"（JCGT 3(2)）の
// oct（Meyer ほか 2010 の写像として載っている）。12bit ずつの詰め方は自前の設計。
static const uint NORMAL_OCT_BITS = 12;
static const uint NORMAL_OCT_MAX = 4095;

// 菱形の辺で、点を鏡に映す。第 1 象限の辺 x + y = 1 で (x, y) を映すと (1 - y, 1 - x) になる。ほかの象限は、
// 絶対値で第 1 象限に移して映し、元の符号を付け直す。0 は正の側に入れる（符号が無いと、軸の上の点が潰れる）。
float2 MirrorAcrossDiamondEdge(float2 point_in_square)
{
    const float2 mirrored = 1.0 - abs(point_in_square.yx);
    return select(point_in_square >= 0.0, mirrored, -mirrored);
}

// 単位ベクトルを 24bit（上位 12bit が x、下位 12bit が y）にして、R = 上位 8bit、G = 中位 8bit、B = 下位 8bit の
// 0〜1 に分ける（R8G8B8A8_UNORM の RGB に書く）。
float3 EncodeNormalOct24(float3 normal)
{
    const float sum = abs(normal.x) + abs(normal.y) + abs(normal.z);
    float2 oct = normal.xy / sum;
    if (normal.z < 0.0)
    {
        oct = MirrorAcrossDiamondEdge(oct);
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
        oct = MirrorAcrossDiamondEdge(oct);
    }
    return normalize(float3(oct, z));
}

#endif
