// 空気遠近の 3D LUT を作る（FR-TOD-04）。カメラから画面の各 UV の向きへ、32 km までを 32 枚に均等に分けて進み、
// 枚ごとに、そこまでの散乱光（RGB）と平均透過率（A）を書く。式は Sky-View LUT（Atmosphere.hlsl）と同じ
// （太陽の単一散乱 + 多重散乱の LUT）で、地面の反射は足さない。
// 参考: Hillaire 2020 "A Scalable and Production Ready Sky and Atmosphere Rendering Technique"。
//
// ルート定数: 0 リングの番号  1 フレームの定数のオフセット  2 大気パラメータの SRV の番号
//             3 Transmittance の UAV の番号  4 Multi-Scattering の UAV の番号  5 空気遠近の LUT の UAV の番号
#include "AerialPerspectiveCommon.hlsli"
#include "AtmosphereCommon.hlsli"

cbuffer AerialPerspectiveLutConstants : register(b0)
{
    uint frame_ring_index;
    uint frame_ring_offset;
    uint params_index;
    uint transmittance_index;
    uint multi_scattering_index;
    uint lut_index;
};

static const uint FRAME_INVERSE_VIEW_PROJ = 128;
// 1 枚（1 km）の中の刻みの数。
static const uint STEPS_PER_SLICE = 4;
// 地面より下の点は、地面のこの高さ（km）まで押し上げて大気を引く（地面の中では太陽の透過率が 0 になるため。
// 地面で打ち切らないので、画面の隣の列との補間が途切れない）。テストの CPU 参照と同じにする。
static const float MIN_ALTITUDE_KM = 0.01;

[numthreads(8, 8, 1)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
    if (any(id.xy >= AERIAL_PERSPECTIVE_SIZE))
    {
        return;
    }
    ByteAddressBuffer ring = ResourceDescriptorHeap[frame_ring_index];
    StructuredBuffer<float4> p = ResourceDescriptorHeap[params_index];
    RWStructuredBuffer<float4> transmittance = ResourceDescriptorHeap[transmittance_index];
    RWStructuredBuffer<float4> multi_scattering = ResourceDescriptorHeap[multi_scattering_index];
    RWStructuredBuffer<float4> lut = ResourceDescriptorHeap[lut_index];
    const Atmosphere a = LoadAtmosphere(p);

    // 向きは Sky.hlsl と同じ式（遠い側の点と近い側の点の差）。
    const float4x4 inverse_view_projection = float4x4(
        asfloat(ring.Load4(frame_ring_offset + FRAME_INVERSE_VIEW_PROJ)),
        asfloat(ring.Load4(frame_ring_offset + FRAME_INVERSE_VIEW_PROJ + 16)),
        asfloat(ring.Load4(frame_ring_offset + FRAME_INVERSE_VIEW_PROJ + 32)),
        asfloat(ring.Load4(frame_ring_offset + FRAME_INVERSE_VIEW_PROJ + 48)));
    const float2 uv = (float2(id.xy) + 0.5) / float(AERIAL_PERSPECTIVE_SIZE);
    const float2 ndc = uv * float2(2, -2) + float2(-1, 1);
    const float4 far_h = mul(float4(ndc, 0.0, 1.0), inverse_view_projection);
    const float4 near_h = mul(float4(ndc, 1.0, 1.0), inverse_view_projection);
    const float3 dir = normalize(far_h.xyz / far_h.w - near_h.xyz / near_h.w);

    const float3 origin = float3(0, a.bottom + a.camera_height, 0);
    const float cos_sun = dot(dir, a.sun_direction);
    const float phase_r = RayleighPhase(cos_sun);
    const float phase_m = CornetteShanksMiePhase(a.mie_g, cos_sun);
    const float dt =
        AERIAL_PERSPECTIVE_MAX_DISTANCE_KM / float(AERIAL_PERSPECTIVE_SLICE_COUNT) / float(STEPS_PER_SLICE);

    float3 scattering = 0;
    float3 throughput = 1;
    for (uint slice = 0; slice < AERIAL_PERSPECTIVE_SLICE_COUNT; ++slice)
    {
        for (uint step = 0; step < STEPS_PER_SLICE; ++step)
        {
            const float t = (float(slice * STEPS_PER_SLICE + step) + 0.5) * dt;
            const float3 raw = origin + dir * t;
            const float raw_r = length(raw);
            const float r = max(raw_r, a.bottom + MIN_ALTITUDE_KM);
            const float3 position = raw * (r / raw_r);
            float3 rayleigh, mie, extinction;
            SampleMedium(a, r - a.bottom, rayleigh, mie, extinction);
            const float mu_s = dot(position, a.sun_direction) / r;
            const float3 sun_t = SunTransmittance(transmittance, a, position);
            const float3 psi = MultiScatteringLookup(multi_scattering, a, r, mu_s);
            const float3 source =
                a.sun_color * (sun_t * (rayleigh * phase_r + mie * phase_m) + psi * (rayleigh + mie));
            const float3 step_t = exp(-extinction * dt);
            scattering += throughput * (source - source * step_t) / max(extinction, 1e-12);
            throughput *= step_t;
        }
        const uint index = (slice * AERIAL_PERSPECTIVE_SIZE + id.y) * AERIAL_PERSPECTIVE_SIZE + id.x;
        lut[index] = float4(scattering, dot(throughput, 1.0 / 3.0));
    }
}
