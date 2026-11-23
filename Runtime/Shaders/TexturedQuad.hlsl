// 画面いっぱいの四角形に、bindless のテクスチャを貼る（FR-RHI-04）。
// ルート定数: 0 = テクスチャ（ResourceDescriptorHeap）の番号、1 = サンプラ（SamplerDescriptorHeap）の番号。
cbuffer Constants : register(b0)
{
    uint texture_index;
    uint sampler_index;
};

struct Interpolants
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

Interpolants VSMain(uint id : SV_VertexID)
{
    // 2 つの三角形（左上、右上、左下、左下、右上、右下）。
    static const float2 CORNERS[6] = {float2(-1, 1),  float2(1, 1),  float2(-1, -1),
                                      float2(-1, -1), float2(1, 1),  float2(1, -1)};
    const float2 corner = CORNERS[id];
    Interpolants output;
    output.position = float4(corner, 0, 1);
    output.uv = float2(corner.x * 0.5 + 0.5, 0.5 - corner.y * 0.5);
    return output;
}

float4 PSMain(Interpolants input) : SV_Target
{
    Texture2D<float4> source = ResourceDescriptorHeap[texture_index];
    SamplerState texture_sampler = SamplerDescriptorHeap[sampler_index];
    return source.Sample(texture_sampler, input.uv);
}
