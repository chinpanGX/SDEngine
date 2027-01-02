// 粒と、後ろの不透明の物との境目のぼかし（Soft Particles）。
#ifndef PARTICLE_SOFT_HLSLI
#define PARTICLE_SOFT_HLSLI

#include "DrawCommon.hlsli"
#include "ParticleGeometry.hlsli"

// 粒に残す割合。soft は、消える深度の差（m）と、1 ÷ (元の濃さになる差 - 消える差)。
float GetSoftParticleFade(ByteAddressBuffer ring, uint depth_index, float2 pixel, float3 world_position, float2 soft)
{
    Texture2D<float> depth_texture = ResourceDescriptorHeap[depth_index];
    const float depth = depth_texture.Load(int3(int2(pixel), 0));
    // Reverse-Z の 0 は空。後ろに物が無い。
    if (depth <= 0.0)
    {
        return 1.0;
    }
    const float4x4 inverse_view_projection = float4x4(
        asfloat(ring.Load4(frame_ring_offset + FRAME_INVERSE_VIEW_PROJ)),
        asfloat(ring.Load4(frame_ring_offset + FRAME_INVERSE_VIEW_PROJ + 16)),
        asfloat(ring.Load4(frame_ring_offset + FRAME_INVERSE_VIEW_PROJ + 32)),
        asfloat(ring.Load4(frame_ring_offset + FRAME_INVERSE_VIEW_PROJ + 48)));
    const float2 uv = pixel * asfloat(ring.Load2(frame_ring_offset + FRAME_SCREEN + 8));
    const float4 behind = mul(float4(uv * float2(2, -2) + float2(-1, 1), depth, 1.0), inverse_view_projection);
    // 画面の端でも同じ濃さになるように、カメラからの距離ではなく、カメラの前の向きの差で測る。
    const float3 forward = normalize(cross(asfloat(ring.Load3(object_ring_offset + BATCH_CAMERA_RIGHT)),
                                           asfloat(ring.Load3(object_ring_offset + BATCH_CAMERA_UP))));
    const float difference = dot(behind.xyz / behind.w - world_position, forward);
    return saturate((difference - soft.x) * soft.y);
}

#endif
