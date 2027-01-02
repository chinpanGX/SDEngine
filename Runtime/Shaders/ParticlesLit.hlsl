// 光を受ける粒を Scene Color（HDR）に描く。光の計算は、メッシュの半透明の Lit と同じ（TransparentLighting.hlsli）。
// 点の計算と、重ね方ごとの出し方は、光を受けない粒（Particles.hlsl）と同じ。
//
// ルート定数は DrawCommon.hlsli のとおり。object_ring_offset は、部品の定数（ParticleBatchConstants）の場所。
#include "DrawCommon.hlsli"
#include "ParticleGeometry.hlsli"
#include "ParticleOutput.hlsli"
#include "TransparentLighting.hlsli"

static const uint NO_NORMAL_TEXTURE = 0xFFFFFFFF;

struct ParticleLitInterpolants
{
    float4 position : SV_Position;
    float3 world_position : TEXCOORD0;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD1;
    float4 color : COLOR0;
    nointerpolation uint2 cell : TEXCOORD2;
};

ParticleLitInterpolants ParticleLitVS(uint id : SV_VertexID)
{
    ByteAddressBuffer ring = ResourceDescriptorHeap[frame_ring_index];
    const ParticleVertex computed = ComputeParticleVertex(ring, id);
    ParticleLitInterpolants output;
    output.position = computed.position;
    output.world_position = computed.world_position;
    output.normal = computed.normal;
    output.uv = computed.uv;
    output.color = computed.color;
    output.cell = computed.cell;
    return output;
}

float4 ParticleLitPS(ParticleLitInterpolants input) : SV_Target
{
    ByteAddressBuffer ring = ResourceDescriptorHeap[frame_ring_index];
    const float4 base_color = asfloat(ring.Load4(object_ring_offset + BATCH_BASE_COLOR));
    const float3 camera_position = asfloat(ring.Load3(frame_ring_offset + FRAME_CAMERA));
    const uint4 lit = ring.Load4(object_ring_offset + BATCH_LIT);
    SamplerState linear_sampler = SamplerDescriptorHeap[ring.Load(frame_ring_offset + FRAME_CAMERA + 12)];
    Texture2D<float4> base_texture = ResourceDescriptorHeap[ring.Load(object_ring_offset + BATCH_MAX_SIZE + 4)];

    const float4 tinted = SampleCell(base_texture, linear_sampler, ring.Load2(object_ring_offset + BATCH_SHEET),
                                     input.cell, input.uv) *
                          base_color * input.color;

    float3 normal = normalize(input.normal);
    // 四角は両面を描く。負の大きさでは四角の巻きの向きが逆になり、SV_IsFrontFace では、カメラを向いた法線まで反転する。
    const bool is_mesh = ring.Load(object_ring_offset + BATCH_BASIS_FORWARD + 12) >= GEOMETRY_MESH;
    if (!is_mesh && dot(normal, camera_position - input.world_position) < 0.0)
    {
        normal = -normal;
    }
    if (lit.w != NO_NORMAL_TEXTURE)
    {
        normal = ApplyNormalTexture(lit.w, asfloat(lit.z), linear_sampler, normal, input.world_position, input.uv);
    }

    TransparentSurface surface;
    surface.world_position = input.world_position;
    surface.normal = normal;
    surface.albedo = tinted.rgb;
    surface.metallic = asfloat(lit.x);
    surface.smoothness = asfloat(lit.y);
    surface.occlusion = 1.0;
    // Emission には、粒の色も透明度も掛けない。
    surface.emission = asfloat(ring.Load3(object_ring_offset + BATCH_EMISSION));
    const float3 color = ShadeTransparentLit(ring, surface, input.position) *
                         GetPreExposure(ring.Load(frame_ring_offset + FRAME_EXPOSURE));
    return ComposeParticle(ring, color, saturate(tinted.a), input.position, input.world_position);
}
