// デバッグ表示のシェーダ（FR-SV-08）。Deferred Lighting から Tonemap までの代わりに登録する 2 つのパス:
//   PSMain    GBuffer から選んだ項目を、線形の値のまま R16G16B16A16_FLOAT のデバッグの描画先へ書く（露出もトーンマップも
//             通さない。Albedo は GBuffer0 の RGB（_SRGB の形式から読むので線形）、Normal は n * 0.5 + 0.5）。
//             GBuffer の無い画素（深度 0）は黒。
//   PSPresent デバッグの描画先を出力へ写す。出力が sRGB の形式でないときは、ここで sRGB の符号化をする。
//   PSFill    出力を 1 色で塗る（Wireframe の背景。ClearRenderTarget は出力の作成時のクリア色と違うと Debug Layer
//             が警告するので、描いて塗る）。
//
// ルート定数: 0 GBuffer0 の SRV  1 GBuffer2 の SRV  2 深度の SRV  3 項目（DebugViewMode と同じ値。1 Albedo、2 Normal、3 Smoothness、4 Metallic、5 Ambient Occlusion）
//             4 デバッグの描画先の SRV（PSPresent）  5 sRGB の符号化をするか（0 か 1。PSPresent、PSFill）
//             9 GBuffer1 の SRV（Metallic = R、Ambient Occlusion = A）
//             10 GTAO の AO の SRV（無いときは 0xFFFFFFFF。Ambient Occlusion の表示で GBuffer1 の A と掛ける）
//             6〜8 塗りつぶしの色 RGB（float のビット。PSFill。表示の値で、sRGB の出力のときは線形に直して書く）
#include "GBufferEncoding.hlsli"

cbuffer DebugViewConstants : register(b0)
{
    uint gbuffer0_index;
    uint gbuffer2_index;
    uint depth_index;
    uint mode;
    uint debug_view_index;
    uint encode_srgb;
    uint fill_r;
    uint fill_g;
    uint fill_b;
    uint gbuffer1_index;
    uint ambient_occlusion_index;
};

static const uint NO_TEXTURE = 0xFFFFFFFF;

static const uint MODE_ALBEDO = 1;
static const uint MODE_NORMAL = 2;
static const uint MODE_SMOOTHNESS = 3;
static const uint MODE_METALLIC = 4;
static const uint MODE_AMBIENT_OCCLUSION = 5;

float4 VSMain(uint id : SV_VertexID) : SV_Position
{
    const float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

float4 PSMain(float4 position : SV_Position) : SV_Target
{
    const int3 pixel = int3(int2(position.xy), 0);
    Texture2D<float> depth_texture = ResourceDescriptorHeap[depth_index];
    if (depth_texture.Load(pixel) <= 0.0)
    {
        return float4(0, 0, 0, 1);
    }
    float3 color = float3(0, 0, 0);
    if (mode == MODE_ALBEDO)
    {
        Texture2D<float4> gbuffer0 = ResourceDescriptorHeap[gbuffer0_index];
        color = gbuffer0.Load(pixel).rgb;
    }
    else if (mode == MODE_NORMAL)
    {
        Texture2D<float4> gbuffer2 = ResourceDescriptorHeap[gbuffer2_index];
        color = DecodeNormalOct24(gbuffer2.Load(pixel).rgb) * 0.5 + 0.5;
    }
    else if (mode == MODE_SMOOTHNESS)
    {
        Texture2D<float4> gbuffer2 = ResourceDescriptorHeap[gbuffer2_index];
        color = gbuffer2.Load(pixel).a;
    }
    else if (mode == MODE_METALLIC)
    {
        Texture2D<float4> gbuffer1 = ResourceDescriptorHeap[gbuffer1_index];
        color = gbuffer1.Load(pixel).r;
    }
    else if (mode == MODE_AMBIENT_OCCLUSION)
    {
        Texture2D<float4> gbuffer1 = ResourceDescriptorHeap[gbuffer1_index];
        float occlusion = gbuffer1.Load(pixel).a;
        if (ambient_occlusion_index != NO_TEXTURE)
        {
            Texture2D<float> ambient_occlusion = ResourceDescriptorHeap[ambient_occlusion_index];
            occlusion *= ambient_occlusion.Load(pixel);
        }
        color = occlusion;
    }
    return float4(color, 1.0);
}

float3 LinearToSrgb(float3 value)
{
    return select(value <= 0.0031308, value * 12.92, 1.055 * pow(value, 1.0 / 2.4) - 0.055);
}

float4 PSPresent(float4 position : SV_Position) : SV_Target
{
    Texture2D<float4> debug_view = ResourceDescriptorHeap[debug_view_index];
    const float3 color = saturate(debug_view.Load(int3(int2(position.xy), 0)).rgb);
    return float4(encode_srgb != 0 ? LinearToSrgb(color) : color, 1.0);
}

float4 PSFill(float4 position : SV_Position) : SV_Target
{
    const float3 color = float3(asfloat(fill_r), asfloat(fill_g), asfloat(fill_b));
    const float3 linear_color = select(color <= 0.04045, color / 12.92, pow((color + 0.055) / 1.055, 2.4));
    return float4(encode_srgb != 0 ? color : linear_color, 1.0);
}
