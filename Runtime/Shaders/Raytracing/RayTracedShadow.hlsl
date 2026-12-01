// RT の影のマスク（FR-GI-01）。サンプル 1 つ（画素 1 つ分の位置と法線）を 1 スレッドが受け持ち、Directional Light へ
// レイを飛ばして、光が届けば 1、遮られれば 0 を書く。
//
// ルート定数: 0 サンプルの並び（StructuredBuffer<ShadowSample>）の SRV の番号  1 出力（RWStructuredBuffer<uint>）の
//             UAV の番号  2 サンプルの数  3 TLAS の SRV の番号  4〜6 光へ向かう単位ベクトル（asuint の float3）

#include "RaytracingCommon.hlsli"

cbuffer ShadowConstants : register(b0)
{
    uint samples_index;
    uint output_index;
    uint sample_count;
    uint tlas_index;
    float3 to_light;
};

struct ShadowSample
{
    float3 position;
    // カメラからの距離（m）。レイの始点のずらし方に使う。
    float distance;
    float3 normal;
    // 0 ならこのサンプルは幾何が無い（空）。出力も 0 にする。
    uint valid;
};

// 法線方向へずらす量: 0.01 m * 距離 / 10 m、下限 0.001 m（FR-GI-01 の決めたこと 5）。値は 1 か所にまとめる。
static const float SHADOW_RAY_NORMAL_OFFSET = 0.01f;

[numthreads(64, 1, 1)] void CSMain(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= sample_count)
    {
        return;
    }
    StructuredBuffer<ShadowSample> samples = ResourceDescriptorHeap[samples_index];
    RWStructuredBuffer<uint> output = ResourceDescriptorHeap[output_index];
    RaytracingAccelerationStructure scene = ResourceDescriptorHeap[tlas_index];

    const ShadowSample s = samples[id.x];
    if (s.valid == 0)
    {
        output[id.x] = 0;
        return;
    }
    const float offset = max(0.001f, SHADOW_RAY_NORMAL_OFFSET * s.distance / 10.0f);
    const float3 origin = s.position + s.normal * offset;
    output[id.x] = TraceShadowRay(scene, origin, to_light) ? 0u : 1u;
}
