// 大気散乱の 3 つの LUT を作るコンピュート（FR-RND-05。D-RND-06）。式は AtmosphereCommon.hlsli。
// 出典: Hillaire 2020（https://sebh.github.io/publications/egsr2020.pdf）。
//
// ルート定数: 0 パラメータ（StructuredBuffer<float4> 8 個）の SRV  1 Transmittance（RWStructuredBuffer<float4>、256x64）の UAV
//             2 Multi-scattering（32x32）の UAV  3 Sky-View（192x108）の UAV
// LUT は太陽の水平の向きを +x にした座標で作る（太陽は xy 平面の中。方位差だけを SkyViewLookup が使う）。
#include "AtmosphereCommon.hlsli"

cbuffer AtmosphereConstants : register(b0)
{
    uint params_index;
    uint transmittance_index;
    uint multi_scattering_index;
    uint sky_view_index;
};

Atmosphere LoadLocalAtmosphere()
{
    StructuredBuffer<float4> p = ResourceDescriptorHeap[params_index];
    Atmosphere a = LoadAtmosphere(p);
    const float sy = clamp(a.sun_direction.y, -1.0f, 1.0f);
    a.sun_direction = float3(sqrt(max(0.0f, 1.0f - sy * sy)), sy, 0.0f);
    return a;
}

[numthreads(8, 8, 1)]
void TransmittanceMain(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= TRANSMITTANCE_W || id.y >= TRANSMITTANCE_H)
    {
        return;
    }
    const Atmosphere a = LoadLocalAtmosphere();
    RWStructuredBuffer<float4> lut = ResourceDescriptorHeap[transmittance_index];
    float r, mu;
    TransmittanceUvToParams(a, (float2(id.xy) + 0.5f) / float2(TRANSMITTANCE_W, TRANSMITTANCE_H), r, mu);
    const float3 origin = float3(0, r, 0);
    const float3 dir = float3(sqrt(max(0.0f, 1.0f - mu * mu)), mu, 0);
    const float len = RaySphere(origin, dir, a.top);
    const float dt = max(len, 0.0f) / TRANSMITTANCE_STEP_COUNT;
    float3 optical_depth = 0;
    for (uint i = 0; i < TRANSMITTANCE_STEP_COUNT; ++i)
    {
        const float3 p = origin + dir * ((i + 0.5f) * dt);
        float3 rayleigh, mie, extinction;
        SampleMedium(a, length(p) - a.bottom, rayleigh, mie, extinction);
        optical_depth += extinction * dt;
    }
    lut[id.y * TRANSMITTANCE_W + id.x] = float4(exp(-optical_depth), 1);
}

[numthreads(8, 8, 1)]
void MultiScatteringMain(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= MULTI_SCATTERING_SIZE || id.y >= MULTI_SCATTERING_SIZE)
    {
        return;
    }
    Atmosphere a = LoadLocalAtmosphere();
    RWStructuredBuffer<float4> trans = ResourceDescriptorHeap[transmittance_index];
    RWStructuredBuffer<float4> lut = ResourceDescriptorHeap[multi_scattering_index];
    const float2 uv = (float2(id.xy) + 0.5f) / MULTI_SCATTERING_SIZE;
    const float mu_s = uv.x * 2.0f - 1.0f;
    const float r = a.bottom + uv.y * uv.y * (a.top - a.bottom);
    a.sun_direction = float3(sqrt(max(0.0f, 1.0f - mu_s * mu_s)), mu_s, 0.0f);
    const float3 origin = float3(0, r, 0);

    float3 l1_sum = 0;
    float3 fms_sum = 0;
    for (uint dy = 0; dy < MS_DIRECTION_SIDE; ++dy)
    {
        for (uint dx = 0; dx < MS_DIRECTION_SIDE; ++dx)
        {
            // 球面を cos と方位で一様に 8 x 8 に分ける。
            const float cos_t = 1.0f - 2.0f * (dy + 0.5f) / MS_DIRECTION_SIDE;
            const float phi = 2.0f * ATM_PI * (dx + 0.5f) / MS_DIRECTION_SIDE;
            const float sin_t = sqrt(max(0.0f, 1.0f - cos_t * cos_t));
            const float3 dir = float3(sin_t * cos(phi), cos_t, sin_t * sin(phi));

            const float tg = RaySphere(origin, dir, a.bottom);
            const bool hit_ground = tg > 0.0f;
            const float len = hit_ground ? tg : RaySphere(origin, dir, a.top);
            const float dt = max(len, 0.0f) / MS_STEP_COUNT;
            float3 throughput = 1;
            for (uint i = 0; i < MS_STEP_COUNT; ++i)
            {
                const float3 p = origin + dir * ((i + 0.5f) * dt);
                float3 rayleigh, mie, extinction;
                SampleMedium(a, length(p) - a.bottom, rayleigh, mie, extinction);
                const float3 scattering = rayleigh + mie;
                const float3 step_t = exp(-extinction * dt);
                const float3 inv_ext = 1.0f / max(extinction, 1e-9f);
                const float3 source = SunTransmittance(trans, a, p) * scattering * (1.0f / (4.0f * ATM_PI));
                l1_sum += throughput * (source - source * step_t) * inv_ext;
                fms_sum += throughput * (scattering - scattering * step_t) * inv_ext;
                throughput *= step_t;
            }
            if (hit_ground)
            {
                const float3 pg = origin + dir * len;
                const float3 n = normalize(pg);
                l1_sum += throughput * a.ground_albedo * SunTransmittance(trans, a, pg) * max(0.0f, dot(n, a.sun_direction)) / ATM_PI;
            }
        }
    }
    const float inv_n = 1.0f / (MS_DIRECTION_SIDE * MS_DIRECTION_SIDE);
    const float3 l1 = l1_sum * inv_n;
    const float3 fms = fms_sum * inv_n;
    lut[id.y * MULTI_SCATTERING_SIZE + id.x] = float4(l1 / (1.0f - fms), 1);
}

[numthreads(8, 8, 1)]
void SkyViewMain(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= SKY_VIEW_W || id.y >= SKY_VIEW_H)
    {
        return;
    }
    const Atmosphere a = LoadLocalAtmosphere();
    RWStructuredBuffer<float4> trans = ResourceDescriptorHeap[transmittance_index];
    RWStructuredBuffer<float4> ms = ResourceDescriptorHeap[multi_scattering_index];
    RWStructuredBuffer<float4> lut = ResourceDescriptorHeap[sky_view_index];
    const float r = a.bottom + a.camera_height;
    bool hit_ground_param;
    float view_cos, lv;
    SkyViewUvToParams(a, (float2(id.xy) + 0.5f) / float2(SKY_VIEW_W, SKY_VIEW_H), r, hit_ground_param, view_cos, lv);
    const float3 origin = float3(0, r, 0);
    const float3 dir = float3(sqrt(max(0.0f, 1.0f - view_cos * view_cos)) * lv, view_cos,
                              sqrt(max(0.0f, 1.0f - view_cos * view_cos)) * sqrt(max(0.0f, 1.0f - lv * lv)));
    const float tg = RaySphere(origin, dir, a.bottom);
    const bool hit_ground = tg > 0.0f;
    const float len = hit_ground ? tg : RaySphere(origin, dir, a.top);
    const float cos_sun = dot(dir, a.sun_direction);
    const float phase_r = RayleighPhase(cos_sun);
    const float phase_m = CornetteShanksMiePhase(a.mie_g, cos_sun);
    float3 radiance = 0;
    float3 throughput = 1;
    for (uint i = 0; i < SKY_VIEW_STEP_COUNT; ++i)
    {
        // 刻みは視点の近くを細かく取る（t = len * u^2）。地平線の近くで、長い視線の手前の濃い層を粗くしないため。
        const float u0 = (float)i / SKY_VIEW_STEP_COUNT;
        const float u1 = (float)(i + 1) / SKY_VIEW_STEP_COUNT;
        const float t0 = max(len, 0.0f) * u0 * u0;
        const float t1 = max(len, 0.0f) * u1 * u1;
        const float dt = t1 - t0;
        const float3 p = origin + dir * (0.5f * (t0 + t1));
        const float pr = length(p);
        float3 rayleigh, mie, extinction;
        SampleMedium(a, pr - a.bottom, rayleigh, mie, extinction);
        const float mu_s = dot(p, a.sun_direction) / pr;
        const float3 psi = MultiScatteringLookup(ms, a, pr, mu_s);
        const float3 source = a.sun_color * (SunTransmittance(trans, a, p) * (rayleigh * phase_r + mie * phase_m) + psi * (rayleigh + mie));
        const float3 step_t = exp(-extinction * dt);
        radiance += throughput * (source - source * step_t) / max(extinction, 1e-9f);
        throughput *= step_t;
    }
    if (hit_ground)
    {
        const float3 pg = origin + dir * len;
        const float3 n = normalize(pg);
        radiance += throughput * a.sun_color * a.ground_albedo * SunTransmittance(trans, a, pg) * max(0.0f, dot(n, a.sun_direction)) / ATM_PI;
    }
    lut[id.y * SKY_VIEW_W + id.x] = float4(radiance, 1);
}
