// Final のパス（Final.hlsl）と、そのあとの FXAA（FinalFxaa.hlsl）が共有する、ルート定数、頂点シェーダ、出力の符号化。
//
// ルート定数（FinalConstants と同じ並び）: 0 入力の SRV  1 出力の符号化（OUTPUT_ENCODING_*）  2 ディザをするか（0 か 1）
//   3 Film Grain のテクスチャの SRV  4 強さ（0 なら掛けない）  5 応答  6-7 テクスチャの UV の起点（フレームごと）
//   8-9 出力に書く範囲の左上（画素）  10-11 出力の 1 画素あたりの入力の画素の数（1 なら等倍）
//   12 Paper White（nit）  13 Min Nits  14 Max Nits（12-14 は HDR 出力のときだけ使う）
//   15 深度の SRV  16 背景の色を塗るか（0 か 1）  17-19 背景の色（リニア RGB）
//
// HDR 出力（HDR10 と scRGB）は、入力の 1.0 を Paper White の nit にし、Min / Max Nits で切ってから
// 符号化する。SDR のように 0 〜 1 に切らない。
#ifndef SDENGINE_FINAL_COMMON_HLSLI
#define SDENGINE_FINAL_COMMON_HLSLI

#include "Dither.hlsli"
#include "OutputEncoding.hlsli"

// C++ の OutputEncoding と同じ値。0 は線形のまま（_SRGB の形式は、書き込みで GPU が符号化する）。
static const uint OUTPUT_ENCODING_SRGB = 1;
static const uint OUTPUT_ENCODING_PQ = 2;
static const uint OUTPUT_ENCODING_SCRGB = 3;
static const uint OUTPUT_ENCODING_LINEAR_HDR = 4;

cbuffer FinalConstants : register(b0)
{
    uint input_index;
    uint output_encoding;
    uint dither;
    uint grain_index;
    float grain_intensity;
    float grain_response;
    float grain_offset_x;
    float grain_offset_y;
    float output_offset_x;
    float output_offset_y;
    float input_scale_x;
    float input_scale_y;
    float paper_white;
    float min_nits;
    float max_nits;
    uint background_depth_index;
    uint fill_background;
    float background_color_r;
    float background_color_g;
    float background_color_b;
};

float4 VSMain(uint id : SV_VertexID) : SV_Position
{
    const float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

float3 LinearToSrgb(float3 value)
{
    return select(value <= 0.0031308, value * 12.92, 1.055 * pow(value, 1.0 / 2.4) - 0.055);
}

float3 SrgbToLinear(float3 value)
{
    return select(value <= 0.04045, value / 12.92, pow((value + 0.055) / 1.055, 2.4));
}

// 出力の形式に合わせて符号化する（HDR は nit にしてから切る。SDR は sRGB とディザ）。
float4 EncodeFinalOutput(float3 color, float2 position)
{
    if (output_encoding >= OUTPUT_ENCODING_PQ)
    {
        const float3 nits = clamp(color * paper_white, min_nits, max_nits);
        if (output_encoding == OUTPUT_ENCODING_SCRGB)
        {
            // half に書くので、ディザは掛けない。
            return float4(EncodeScRgb(nits), 1.0f);
        }
        color = EncodePq(Rec709ToRec2020(nits));
        if (dither != 0)
        {
            // 10 ビットの 1 段の幅で、PQ の符号の値に足す。
            color += (InterleavedGradientNoise(position) - 0.5f) / 1023.0f;
        }
        return float4(saturate(color), 1.0f);
    }
    if (output_encoding == OUTPUT_ENCODING_SRGB)
    {
        color = LinearToSrgb(color);
    }
    if (dither != 0)
    {
        // ノイズは、8 ビットに丸める符号（sRGB）の値に、1 段の幅で足す。線形の値に足すと、
        // 暗い側ではノイズが何段分にもなって目立ち、明るい側では 1 段に足りず段が残るため。
        // 出力が _SRGB の形式（符号化が 0）のときは、書き込みで GPU が符号化するので、いったん sRGB にして足し、線形へ戻す。
        const float noise = (InterleavedGradientNoise(position) - 0.5f) / 255.0f;
        if (output_encoding != OUTPUT_ENCODING_SRGB)
        {
            color = SrgbToLinear(saturate(LinearToSrgb(color) + noise));
        }
        else
        {
            color += noise;
        }
    }
    return float4(saturate(color), 1.0f);
}

// 出力の画素の位置から、入力の画素の位置へ（Game View の範囲と伸縮）。
float2 GetSourcePosition(float2 position)
{
    return (position - float2(output_offset_x, output_offset_y)) * float2(input_scale_x, input_scale_y);
}

#endif
