// Final のパス（FR-PP-01）。Uber の出力に、ディザ（IGN）と、必要なら sRGB の符号化をして、出力へ書く。
//
// FR-PP-02: ディザの前に Film Grain を掛ける（D-PP-01）。
//
// ルート定数（FinalConstants と同じ並び）: 0 入力の SRV  1 sRGB の符号化をするか（0 か 1）  2 ディザをするか（0 か 1）
//   3 Film Grain のテクスチャの SRV  4 強さ（0 なら掛けない）  5 応答  6-7 テクスチャの UV の起点（フレームごと）
#include "Dither.hlsli"

cbuffer FinalConstants : register(b0)
{
    uint input_index;
    uint encode_srgb;
    uint dither;
    uint grain_index;
    float grain_intensity;
    float grain_response;
    float grain_offset_x;
    float grain_offset_y;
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
    if (grain_intensity > 0.0f)
    {
        // テクスチャは 1 テクセル 1 画素で、はみ出した分は巻き戻す。起点をフレームごとにずらす。
        Texture2D<float4> grain_texture = ResourceDescriptorHeap[grain_index];
        uint grain_width, grain_height;
        grain_texture.GetDimensions(grain_width, grain_height);
        const int2 size = int2(grain_width, grain_height);
        const int2 texel = (int2(position.xy) + int2(float2(grain_offset_x, grain_offset_y) * float2(size))) % size;
        const float grain = (grain_texture.Load(int3(texel, 0)).r - 0.5f) * 2.0f;
        // 暗い所ほど強く、明るい所ほど弱く（URP と同じ形）。
        const float luminance = dot(color, float3(0.2126f, 0.7152f, 0.0722f));
        const float response = lerp(1.0f, 1.0f - sqrt(luminance), grain_response);
        color += color * grain * grain_intensity * response;
    }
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
