// 仮の出力のパス（FR-RND-01。FR-RND-02 の Tonemap のパスで置き換える）。Scene Color（HDR）を 0〜1 に切って出力へ写す。
// 出力が sRGB の形式でないときは、ここで sRGB の符号化をする。
//
// ルート定数: 0 Scene Color の SRV の番号  1 sRGB の符号化をするか（0 か 1）
cbuffer CopyConstants : register(b0)
{
    uint scene_color_index;
    uint encode_srgb;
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

float4 PSMain(float4 position : SV_Position) : SV_Target
{
    Texture2D<float4> scene_color = ResourceDescriptorHeap[scene_color_index];
    const float3 color = saturate(scene_color.Load(int3(int2(position.xy), 0)).rgb);
    return float4(encode_srgb != 0 ? LinearToSrgb(color) : color, 1.0);
}
