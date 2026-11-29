// 半解像度の GTAO を、フル解像度へ戻す。周りの 2x2 の半解像度の画素を、双線形の重みと深度の近さの重みで混ぜる
// （物体の縁で、奥の面の AO がにじまないように）。空の画素は 1、受け取らない設定のトゥーンの画素はちょうど 1 にする。
//
// ルート定数: 0 半解像度の AO の SRV  1 深度のピラミッドの 1 段目の SRV  2 深度の SRV  3 ステンシルの SRV
//             4 トゥーンに掛けるか（0 か 1）  5-6 半解像度の幅と高さ

cbuffer GtaoUpsampleConstants : register(b0)
{
    uint half_ao_index;
    uint half_depth_index;
    uint depth_index;
    uint stencil_index;
    uint toon_receive;
    uint half_width;
    uint half_height;
};

float4 VSMain(uint id : SV_VertexID) : SV_Position
{
    const float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

float PSMain(float4 position : SV_Position) : SV_Target
{
    const int2 p = int2(position.xy);
    Texture2D<float4> depth_texture = ResourceDescriptorHeap[depth_index];
    const float depth = depth_texture.Load(int3(p, 0)).r;
    if (depth <= 0.0)
    {
        return 1.0;
    }
    Texture2D<uint2> stencil_texture = ResourceDescriptorHeap[stencil_index];
    if (toon_receive == 0 && stencil_texture.Load(int3(p, 0)).y != 0)
    {
        return 1.0;
    }

    Texture2D<float4> half_ao = ResourceDescriptorHeap[half_ao_index];
    Texture2D<float4> half_depth = ResourceDescriptorHeap[half_depth_index];
    const float2 half_position = (float2(p) + 0.5) * 0.5 - 0.5;
    const int2 base = int2(floor(half_position));
    const float2 fraction = half_position - float2(base);
    const int2 last = int2(half_width - 1, half_height - 1);
    float sum = 0.0;
    float weight_sum = 0.0;
    [unroll] for (int j = 0; j < 2; ++j)
    {
        [unroll] for (int i = 0; i < 2; ++i)
        {
            const int3 q = int3(clamp(base + int2(i, j), int2(0, 0), last), 0);
            const float bilinear = (i == 0 ? 1.0 - fraction.x : fraction.x) * (j == 0 ? 1.0 - fraction.y : fraction.y);
            const float relative = abs(half_depth.Load(q).r - depth) / max(depth, 1e-6);
            const float weight = bilinear * max(1e-3, 1.0 - saturate(relative * 20.0));
            sum += half_ao.Load(q).r * weight;
            weight_sum += weight;
        }
    }
    return weight_sum > 0.0 ? sum / weight_sum : 1.0;
}
