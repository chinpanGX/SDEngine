// SCGI のサンプル集め（FR-GI-04。FR-GI-03 決めたこと 5）。GBuffer の深度と法線から、半解像度の画素ごとに
// 2x2 の左上の画素の面を 1 つ読み、SurfaceCache のサンプル表（gpu_samples）に書く。1 画素が 1 パッチを指す。
// 空の画素（深度 0）は valid = 0 で書く。並びは y * output_width + x。
#include "SurfaceCacheResolveCommon.hlsli"

// SurfaceCacheCommon.hlsli の SurfaceCacheSample と同じ並び（32 バイト）。cbuffer がぶつかるため include しない。
struct GatheredSample
{
    float3 position;
    float distance;
    float3 normal;
    uint valid;
};

[numthreads(8, 8, 1)] void CSMain(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= output_width || id.y >= output_height)
    {
        return;
    }
    const int2 guide = min(int2(id.xy * 2), int2(GetGuideSize()) - 1);
    float3 position = 0.0f;
    float3 normal = float3(0.0f, 1.0f, 0.0f);
    GatheredSample sample = (GatheredSample)0;
    if (LoadSurface(guide, position, normal))
    {
        sample.position = position;
        sample.distance = length(position - camera_position);
        sample.normal = normal;
        sample.valid = 1;
    }
    RWStructuredBuffer<GatheredSample> samples = ResourceDescriptorHeap[output_uav];
    samples[id.y * output_width + id.x] = sample;
}
