// パス 1: Depth Prepass の MToon の分（FR-TOON-03）。OPAQUE と MASK の MToon の深度だけを書く（ステンシルの印は PSO）。
// 頂点シェーダは MToon.hlsl の MToonVS をそのまま使う（Toon Forward の深度比較が EQUAL なので、深度をビットまで
// 一致させる）。MASK は、MToon.hlsl の PSMain と同じ式で画素を抜く。
#include "MToon.hlsl"

void PSDepth(ToonInterpolants input)
{
    ByteAddressBuffer ring = ResourceDescriptorHeap[frame_ring_index];
    const uint sampler_index = ring.Load(frame_ring_offset + FRAME_CAMERA + 12);
    const float4 base_color = asfloat(ring.Load4(object_ring_offset + TOON_BASE_COLOR));
    const float4 params = asfloat(ring.Load4(object_ring_offset + TOON_PARAMS));
    const uint4 flags = ring.Load4(object_ring_offset + TOON_FLAGS);
    if (flags.x != 0)
    {
        SamplerState texture_sampler = SamplerDescriptorHeap[sampler_index];
        const float4 base_sample = SampleToonTexture(ring, texture_sampler, 0, input.uv);
        clip(base_color.a * base_sample.a - params.z);
    }
}
