// テスト用（FR-RND-09）。(NdotV、NdotL、LdotH、perceptualRoughness) の並びから、Brdf.hlsli の DiffuseBurley を求めて書く。
//
// ルート定数: 0 入力（StructuredBuffer<BurleyCase>）の SRV の番号
//             1 出力（RWStructuredBuffer<float>）の UAV の番号  2 組の数
#include "Brdf.hlsli"

struct BurleyCase
{
    float n_dot_v;
    float n_dot_l;
    float l_dot_h;
    float perceptual_roughness;
};

cbuffer TestConstants : register(b0)
{
    uint input_index;
    uint output_index;
    uint count;
};

[numthreads(64, 1, 1)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= count)
    {
        return;
    }
    StructuredBuffer<BurleyCase> input = ResourceDescriptorHeap[input_index];
    RWStructuredBuffer<float> output = ResourceDescriptorHeap[output_index];
    const BurleyCase c = input[id.x];
    output[id.x] = DiffuseBurley(c.n_dot_v, c.n_dot_l, c.l_dot_h, c.perceptual_roughness);
}
