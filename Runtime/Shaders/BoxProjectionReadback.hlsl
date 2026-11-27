// テスト用（FR-RND-05）。(位置、向き、箱の中心、箱の大きさ、プローブの位置) の並びから、Box Projection の向きを求めて書く。
//
// ルート定数: 0 入力（StructuredBuffer<BoxProjectionCase>）の SRV の番号
//             1 出力（RWStructuredBuffer<float3>）の UAV の番号  2 組の数
#include "BoxProjection.hlsli"

struct BoxProjectionCase
{
    float3 position;
    float3 direction;
    float3 box_center;
    float3 box_size;
    float3 probe_position;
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
    StructuredBuffer<BoxProjectionCase> input = ResourceDescriptorHeap[input_index];
    RWStructuredBuffer<float3> output = ResourceDescriptorHeap[output_index];
    const BoxProjectionCase c = input[id.x];
    output[id.x] = BoxProjectDirection(c.position, c.direction, c.box_center, c.box_size, c.probe_position);
}
