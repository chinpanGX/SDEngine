#ifndef SDENGINE_ATMOSPHERE_COMMON_HLSLI
#define SDENGINE_ATMOSPHERE_COMMON_HLSLI

// 大気散乱の共通の式（FR-RND-05。D-RND-06）。Hillaire 2020 "A Scalable and Production Ready Sky and Atmosphere
// Rendering Technique"（https://sebh.github.io/publications/egsr2020.pdf）の 3 つの LUT の構成による。距離の単位は km。
// 同じ式を Tests/Runtime.Tests/RenderPipeline/AtmosphereReference.cpp が double で解く。式を変えたら両方を直す。
//
// パラメータは StructuredBuffer<float4> の 8 個（RenderPipeline/AtmosphereParameters.h の並びと同じ）。
// LUT は RWStructuredBuffer<float4>（UAV のまま読む。パスの間は UavBarrier）。

static const float ATM_PI = 3.14159265358979323846f;
static const uint TRANSMITTANCE_W = 256;
static const uint TRANSMITTANCE_H = 64;
static const uint MULTI_SCATTERING_SIZE = 32;
static const uint SKY_VIEW_W = 384;
static const uint SKY_VIEW_H = 216;
static const uint MS_DIRECTION_SIDE = 8; // 8 x 8 = 64 方向（Hillaire）
static const uint MS_STEP_COUNT = 64;
static const uint TRANSMITTANCE_STEP_COUNT = 256;
static const uint SKY_VIEW_STEP_COUNT = 128;

struct Atmosphere
{
    float bottom;
    float top;
    float rayleigh_height;
    float mie_height;
    float3 rayleigh_scattering;
    float mie_g;
    float3 mie_scattering;
    float ozone_center;
    float3 mie_absorption;
    float ozone_half_width;
    float3 ozone_absorption;
    float camera_height;
    float3 ground_albedo;
    float3 sun_direction;
    float3 sun_color;
    bool uniform_environment; // テスト用。true なら空は全方向で sun_color
};

Atmosphere LoadAtmosphere(StructuredBuffer<float4> p)
{
    Atmosphere a;
    const float4 v0 = p[0], v1 = p[1], v2 = p[2], v3 = p[3], v4 = p[4], v5 = p[5], v6 = p[6], v7 = p[7];
    a.bottom = v0.x;
    a.top = v0.y;
    a.rayleigh_height = v0.z;
    a.mie_height = v0.w;
    a.rayleigh_scattering = v1.xyz;
    a.mie_g = v1.w;
    a.mie_scattering = v2.xyz;
    a.ozone_center = v2.w;
    a.mie_absorption = v3.xyz;
    a.ozone_half_width = v3.w;
    a.ozone_absorption = v4.xyz;
    a.camera_height = v4.w;
    a.ground_albedo = v5.xyz;
    a.uniform_environment = v5.w > 0.5f;
    a.sun_direction = v6.xyz;
    a.sun_color = v7.xyz;
    return a;
}

float RayleighPhase(float c)
{
    return 3.0f / (16.0f * ATM_PI) * (1.0f + c * c);
}

float CornetteShanksMiePhase(float g, float c)
{
    const float k = 3.0f / (8.0f * ATM_PI) * (1.0f - g * g) / (2.0f + g * g);
    return k * (1.0f + c * c) / pow(max(1.0f + g * g - 2.0f * g * c, 1e-6f), 1.5f);
}

// 高さ h（km）の媒質。
void SampleMedium(Atmosphere a, float h, out float3 rayleigh, out float3 mie, out float3 extinction)
{
    h = max(h, 0.0f); // 惑星の中（float の誤差や地面の下）では、地面の密度で打ち切る。exp のあふれ（inf と NaN）を防ぐ
    const float dr = exp(-h / a.rayleigh_height);
    const float dm = exp(-h / a.mie_height);
    const float doz = max(0.0f, 1.0f - abs(h - a.ozone_center) / a.ozone_half_width);
    rayleigh = a.rayleigh_scattering * dr;
    mie = a.mie_scattering * dm;
    extinction = rayleigh + mie + a.mie_absorption * dm + a.ozone_absorption * doz;
}

// origin（惑星の中心から）から dir の向きの、半径 radius の球との最初の正の交点。無ければ -1。
float RaySphere(float3 origin, float3 dir, float radius)
{
    const float b = dot(origin, dir);
    const float c = dot(origin, origin) - radius * radius;
    const float disc = b * b - c;
    if (disc < 0.0f)
    {
        return -1.0f;
    }
    const float s = sqrt(disc);
    const float t0 = -b - s;
    const float t1 = -b + s;
    return t0 > 0.0f ? t0 : (t1 > 0.0f ? t1 : -1.0f);
}

// ---- Transmittance LUT（Bruneton 2017 の対応）。uv.x = 上端までの距離、uv.y = 地平線までの rho ----
float2 TransmittanceParamsToUv(Atmosphere a, float r, float mu)
{
    const float h = sqrt(a.top * a.top - a.bottom * a.bottom);
    const float rho = sqrt(max(0.0f, r * r - a.bottom * a.bottom));
    const float d = max(0.0f, -r * mu + sqrt(max(0.0f, r * r * mu * mu - r * r + a.top * a.top)));
    const float d_min = a.top - r;
    const float d_max = rho + h;
    return float2(saturate((d - d_min) / max(d_max - d_min, 1e-6f)), sqrt(saturate(rho / h))); // rho は 2 乗で刻み、地面の近くの層を細かく取る
}

void TransmittanceUvToParams(Atmosphere a, float2 uv, out float r, out float mu)
{
    const float h2 = a.top * a.top - a.bottom * a.bottom;
    const float h = sqrt(h2);
    const float rho = uv.y * uv.y * h;
    r = sqrt(rho * rho + a.bottom * a.bottom);
    const float d_min = a.top - r;
    const float d_max = rho + h;
    const float d = d_min + uv.x * (d_max - d_min);
    mu = d < 1e-6f ? 1.0f : clamp((h2 - rho * rho - d * d) / (2.0f * r * d), -1.0f, 1.0f);
}

float4 BilinearFetch(RWStructuredBuffer<float4> lut, float2 uv, uint2 size)
{
    const float2 p = clamp(uv * size - 0.5f, 0.0f, size - 1.0f);
    const uint2 i0 = (uint2)floor(p);
    const uint2 i1 = min(i0 + 1, size - 1);
    const float2 f = p - i0;
    const float4 a = lut[i0.y * size.x + i0.x];
    const float4 b = lut[i0.y * size.x + i1.x];
    const float4 c = lut[i1.y * size.x + i0.x];
    const float4 d = lut[i1.y * size.x + i1.x];
    return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}

// r（km）から mu の向きに大気の上端までの透過率。
// 透過率は指数で減るので、光学的厚み（-log）の空間で補間する（低い太陽での青の過小を避ける）。
float3 TransmittanceLookup(RWStructuredBuffer<float4> lut, Atmosphere a, float r, float mu)
{
    const uint2 size = uint2(TRANSMITTANCE_W, TRANSMITTANCE_H);
    const float2 uv = TransmittanceParamsToUv(a, r, mu);
    const float2 p = clamp(uv * size - 0.5f, 0.0f, size - 1.0f);
    const uint2 i0 = (uint2)floor(p);
    const uint2 i1 = min(i0 + 1, size - 1);
    const float2 f = p - i0;
    const float3 la = -log(max(lut[i0.y * size.x + i0.x].rgb, 1e-30f));
    const float3 lb = -log(max(lut[i0.y * size.x + i1.x].rgb, 1e-30f));
    const float3 lc = -log(max(lut[i1.y * size.x + i0.x].rgb, 1e-30f));
    const float3 ld = -log(max(lut[i1.y * size.x + i1.x].rgb, 1e-30f));
    return exp(-lerp(lerp(la, lb, f.x), lerp(lc, ld, f.x), f.y));
}

// 点 p から太陽までの透過率。惑星に隠れていれば 0。
float3 SunTransmittance(RWStructuredBuffer<float4> lut, Atmosphere a, float3 p)
{
    const float r = length(p);
    if (RaySphere(p, a.sun_direction, a.bottom) > 0.0f)
    {
        return 0.0f;
    }
    return TransmittanceLookup(lut, a, r, dot(p, a.sun_direction) / r);
}

// ---- Multi-scattering LUT: uv.x = 太陽の天頂角の cos（-1..1 を 0..1 に）、uv.y = 高さ（bottom..top を 0..1）----
float3 MultiScatteringLookup(RWStructuredBuffer<float4> lut, Atmosphere a, float r, float mu_s)
{
    const float2 uv = float2(mu_s * 0.5f + 0.5f, sqrt(saturate((r - a.bottom) / (a.top - a.bottom))));
    return BilinearFetch(lut, uv, uint2(MULTI_SCATTERING_SIZE, MULTI_SCATTERING_SIZE)).rgb;
}

// ---- Sky-View LUT（Hillaire 2020 の非線形の地平線の写像）。lv = 太陽の水平の向きとの方位差の cos ----
float2 SkyViewParamsToUv(Atmosphere a, bool hit_ground, float view_cos, float lv, float r)
{
    const float horizon = sqrt(max(0.0f, r * r - a.bottom * a.bottom));
    const float beta = acos(clamp(horizon / r, 0.0f, 1.0f));
    const float zenith_horizon = ATM_PI - beta;
    const float angle = acos(clamp(view_cos, -1.0f, 1.0f));
    float v;
    if (!hit_ground)
    {
        const float c = saturate(1.0f - angle / zenith_horizon);
        v = (1.0f - sqrt(c)) * 0.5f;
    }
    else
    {
        const float c = saturate((angle - zenith_horizon) / beta);
        v = sqrt(c) * 0.5f + 0.5f;
    }
    return float2(sqrt(saturate(0.5f - 0.5f * lv)), v);
}

void SkyViewUvToParams(Atmosphere a, float2 uv, float r, out bool hit_ground, out float view_cos, out float lv)
{
    const float horizon = sqrt(max(0.0f, r * r - a.bottom * a.bottom));
    const float beta = acos(clamp(horizon / r, 0.0f, 1.0f));
    const float zenith_horizon = ATM_PI - beta;
    lv = 1.0f - 2.0f * uv.x * uv.x;
    float angle;
    if (uv.y < 0.5f)
    {
        hit_ground = false;
        const float c = 1.0f - 2.0f * uv.y;
        angle = (1.0f - c * c) * zenith_horizon;
    }
    else
    {
        hit_ground = true;
        const float c = 2.0f * uv.y - 1.0f;
        angle = zenith_horizon + c * c * beta;
    }
    view_cos = cos(angle);
}

// 向き（up は +y）の空の放射輝度。LUT は太陽の水平の向きを +x にした座標で作るので、方位差だけを使う。
float3 SkyViewLookup(RWStructuredBuffer<float4> lut, Atmosphere a, float3 dir)
{
    if (a.uniform_environment)
    {
        return a.sun_color;
    }
    const float r = a.bottom + a.camera_height;
    const float2 sun_h = a.sun_direction.xz;
    const float sun_h_len = length(sun_h);
    const float2 sun_axis = sun_h_len > 1e-5f ? sun_h / sun_h_len : float2(1, 0);
    const float dir_h_len = length(dir.xz);
    const float lv = dir_h_len > 1e-5f ? clamp(dot(dir.xz / dir_h_len, sun_axis), -1.0f, 1.0f) : 1.0f;
    const float view_cos = clamp(dir.y, -1.0f, 1.0f);
    const float horizon_cos = -sqrt(max(0.0f, 1.0f - (a.bottom * a.bottom) / (r * r)));
    const bool hit_ground = view_cos < horizon_cos;
    return BilinearFetch(lut, SkyViewParamsToUv(a, hit_ground, view_cos, lv, r), uint2(SKY_VIEW_W, SKY_VIEW_H)).rgb;
}

#endif
