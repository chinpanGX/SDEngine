// 環境キューブから SH9 への射影（FR-RND-05）。キューブはバッファに 6 面 × size × size の float4（RGB と未使用）で持つ。
// 面の並びと画素の向きは Sh9.hlsli。スレッド i（i < 9）が係数 i を、全画素の立体角で重み付けした和で求めて書く。
// 起動時と環境が変わったときだけ走らせるので、画素の和を 9 スレッドで素直に回す（shortcut: 128² × 6 画素で数 ms。重ければ階層の和にする）。
//
// ルート定数: 0 入力（StructuredBuffer<float4>）の SRV の番号  1 出力（RWStructuredBuffer<float4>、9 個）の UAV の番号
//             2 入力の画素の数（6 × size × size）
#include "Sh9.hlsli"

cbuffer TestConstants : register(b0)
{
    uint input_index;
    uint output_index;
    uint texel_count;
};

[numthreads(64, 1, 1)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= 9)
    {
        return;
    }
    StructuredBuffer<float4> cube = ResourceDescriptorHeap[input_index];
    RWStructuredBuffer<float4> output = ResourceDescriptorHeap[output_index];
    const uint size = (uint)round(sqrt(texel_count / 6.0f));
    float3 sum = 0;
    for (uint t = 0; t < texel_count; ++t)
    {
        const uint face = t / (size * size);
        const uint x = (t % (size * size)) % size;
        const uint y = (t % (size * size)) / size;
        float basis[9];
        Sh9Basis(CubeTexelDirection(face, x, y, size), basis);
        sum += cube[t].rgb * (basis[id.x] * CubeTexelSolidAngle(x, y, size));
    }
    output[id.x] = float4(sum, 0);
}
