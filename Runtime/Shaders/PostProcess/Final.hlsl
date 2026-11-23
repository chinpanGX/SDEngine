// Final のパス（FR-PP-01）。Uber の出力に、ディザ（IGN）と、必要なら sRGB の符号化をして、出力へ書く。
//
// ルート定数: 0 入力の SRV の番号  1 sRGB の符号化をするか（0 か 1）  2 ディザをするか（0 か 1）
#include "Dither.hlsli"

cbuffer FinalConstants : register(b0)
{
    uint input_index;
    uint encode_srgb;
    uint dither;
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

float4 PSMain(float4 position : SV_Position) : SV_Target
{
    Texture2D<float4> input = ResourceDescriptorHeap[input_index];
    float3 color = saturate(input.Load(int3(int2(position.xy), 0)).rgb);
    if (encode_srgb != 0)
    {
        color = LinearToSrgb(color);
    }
    if (dither != 0)
    {
        // ノイズは sRGB 空間で足す（URP の ApplyDithering）。出力が _SRGB の形式（encode_srgb == 0）のときは、
        // 書き込みで GPU が符号化するので、いったん sRGB にして足し、線形へ戻す。
        const float noise = (InterleavedGradientNoise(position.xy) - 0.5f) / 255.0f;
        if (encode_srgb == 0)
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
