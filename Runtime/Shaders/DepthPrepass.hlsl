// パス 1: Depth Prepass（D-RND-01）。不透明のメッシュの深度だけを書く。アルファの抜きは GBuffer.hlsl と同じ式
// （深度の比較が EQUAL なので、抜く画素をそろえる）。頂点シェーダは DrawCommon.hlsli の VSMain。
#include "DrawCommon.hlsli"

void PSMain(Interpolants input)
{
    ByteAddressBuffer ring = ResourceDescriptorHeap[frame_ring_index];
    const uint sampler_index = ring.Load(frame_ring_offset + FRAME_CAMERA + 12);
    const float4 base_color = asfloat(ring.Load4(object_ring_offset + OBJECT_BASE_COLOR));
    const float alpha_cutoff = asfloat(ring.Load(object_ring_offset + OBJECT_PARAMS + 12));
    const uint base_texture_index = ring.Load(object_ring_offset + OBJECT_TEXTURES);
    Texture2D<float4> base_texture = ResourceDescriptorHeap[base_texture_index];
    SamplerState linear_sampler = SamplerDescriptorHeap[sampler_index];
    clip(base_color.a * base_texture.Sample(linear_sampler, input.uv).a - alpha_cutoff);
}
