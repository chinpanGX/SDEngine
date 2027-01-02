// 不透明の深度を、そのまま R32 の描画先に写す。粒（Particles.hlsl）が、後ろの物との境目をぼかすときに読む。
//
// ルート定数: 0 深度の SRV の番号

cbuffer ParticleDepthConstants : register(b0)
{
    uint depth_index;
};

float4 VSMain(uint id : SV_VertexID) : SV_Position
{
    const float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

float PSMain(float4 position : SV_Position) : SV_Target
{
    Texture2D<float> depth_texture = ResourceDescriptorHeap[depth_index];
    return depth_texture.Load(int3(int2(position.xy), 0));
}
