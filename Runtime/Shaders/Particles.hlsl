// 粒（Particle System）を Scene Color（HDR）に描く。頂点バッファもインスタンスも使わず、SV_VertexID から点を作る
// （ParticleGeometry.hlsli）。粒はアップロードのリングから、並べたあとの順で読む。深度は読むだけ。
//
// ルート定数は DrawCommon.hlsli のとおり。object_ring_offset は、部品の定数（ParticleBatchConstants）の場所。
#include "DrawCommon.hlsli"
#include "ParticleGeometry.hlsli"
#include "ParticleOutput.hlsli"

struct ParticleInterpolants
{
    float4 position : SV_Position;
    float3 world_position : TEXCOORD0;
    float2 uv : TEXCOORD1;
    float4 color : COLOR0;
    // 絵を分けたときの、コマの列と行。四角の中で変わらない。
    nointerpolation uint2 cell : TEXCOORD2;
};

ParticleInterpolants ParticleVS(uint id : SV_VertexID)
{
    ByteAddressBuffer ring = ResourceDescriptorHeap[frame_ring_index];
    const ParticleVertex computed = ComputeParticleVertex(ring, id);
    ParticleInterpolants output;
    output.position = computed.position;
    output.world_position = computed.world_position;
    output.uv = computed.uv;
    output.color = computed.color;
    output.cell = computed.cell;
    return output;
}

float4 ParticlePS(ParticleInterpolants input) : SV_Target
{
    ByteAddressBuffer ring = ResourceDescriptorHeap[frame_ring_index];
    const float4 base_color = asfloat(ring.Load4(object_ring_offset + BATCH_BASE_COLOR));
    const float3 emission = asfloat(ring.Load3(object_ring_offset + BATCH_EMISSION));
    const uint base_texture_index = ring.Load(object_ring_offset + BATCH_MAX_SIZE + 4);
    SamplerState linear_sampler = SamplerDescriptorHeap[ring.Load(frame_ring_offset + FRAME_CAMERA + 12)];
    Texture2D<float4> base_texture = ResourceDescriptorHeap[base_texture_index];

    const float4 tinted = SampleCell(base_texture, linear_sampler, ring.Load2(object_ring_offset + BATCH_SHEET),
                                     input.cell, input.uv) *
                          base_color * input.color;
    const float alpha = saturate(tinted.a);
    // Emission には、粒の色も透明度も掛けない。
    const float3 color = tinted.rgb + emission;
    // 粒の色には、プリエクスポージャを掛けない（色 1 が、カメラの露出によらず画面の白になる）。
    return ComposeParticle(ring, color, alpha, input.position, input.world_position);
}
