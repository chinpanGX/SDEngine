// 環境光の参照。環境キューブ（RenderPipeline/AtmosphereLuts.h の EnvironmentSizes）の並びと、
// そこから作った SH9、GGX のプリフィルタ、DFG の LUT を、UAV の番号から引く。
// 鏡面をプリフィルタと DFG の 2 つの表に分ける考え方の出典: Karis 2013 "Real Shading in Unreal Engine 4" の
// split sum approximation。DFG の (A, B) の使い方（マルチスキャッタリング補償）は Brdf.hlsli にある。
// このファイルの中身（half の詰め方、キューブの画素の番号、mip の並び、プローブの選び方、表の引き方）は、
// バッファの並びに合わせた自前の設計（出典のコードは無い）。
#ifndef ENVIRONMENT_IBL_HLSLI
#define ENVIRONMENT_IBL_HLSLI

#include "BoxProjection.hlsli"
#include "EnvironmentSettings.hlsli"
#include "Sh9.hlsli"


// R16G16B16A16_FLOAT（half4 を uint2 に詰める）と R16G16_FLOAT（half2 を uint に詰める）の読み書き。
// キューブ、プリフィルタ、DFG はこの形式で持つ（計画 決めたこと 6）。
uint2 PackHalf4(float4 v)
{
    return uint2(f32tof16(v.x) | (f32tof16(v.y) << 16), f32tof16(v.z) | (f32tof16(v.w) << 16));
}
float4 UnpackHalf4(uint2 v)
{
    return float4(f16tof32(v.x), f16tof32(v.x >> 16), f16tof32(v.y), f16tof32(v.y >> 16));
}
uint PackHalf2(float2 v)
{
    return f32tof16(v.x) | (f32tof16(v.y) << 16);
}
float2 UnpackHalf2(uint v)
{
    return float2(f16tof32(v), f16tof32(v >> 16));
}

// 向きから、キューブの画素の番号を求める（CubeTexelDirection の逆）。
uint CubeTexelIndex(float3 d, uint size)
{
    const float3 a = abs(d);
    uint face;
    float u, v, m;
    if (a.x >= a.y && a.x >= a.z)
    {
        m = a.x;
        face = d.x > 0 ? 0 : 1;
        u = d.x > 0 ? -d.z : d.z;
        v = -d.y;
    }
    else if (a.y >= a.z)
    {
        m = a.y;
        face = d.y > 0 ? 2 : 3;
        u = d.x;
        v = d.y > 0 ? d.z : -d.z;
    }
    else
    {
        m = a.z;
        face = d.z > 0 ? 4 : 5;
        u = d.z > 0 ? d.x : -d.x;
        v = -d.y;
    }
    const float2 uv = float2(u, v) / m * 0.5f + 0.5f;
    const uint2 xy = min((uint2)(uv * size), size - 1);
    return (face * size + xy.y) * size + xy.x;
}

// プリフィルタの mip の手前までの画素数（mip ごとに 6 面 × s × s、s = max(CUBE >> mip, 1)）。
uint PrefilterMipOffset(uint mip)
{
    uint offset = 0;
    for (uint i = 0; i < mip; ++i)
    {
        const uint s = max(ENV_CUBE_SIZE >> i, 1u);
        offset += 6 * s * s;
    }
    return offset;
}

// 拡散の入射放射輝度。一様な放射輝度 L の環境では L に等しい（Lambert の拡散は albedo * 戻り値）。
float3 SampleIblDiffuse(uint sh_index, float3 normal)
{
    RWStructuredBuffer<float4> sh = ResourceDescriptorHeap[sh_index];
    float3 c[9];
    [unroll] for (uint i = 0; i < 9; ++i)
    {
        c[i] = sh[i].rgb;
    }
    return EvaluateSh9Irradiance(c, normal) / SH9_PI;
}

float3 SampleIblSpecular(uint prefilter_index, float3 reflection, float perceptual_roughness, uint base = 0)
{
    RWStructuredBuffer<uint2> prefilter = ResourceDescriptorHeap[prefilter_index];
    const float mip_f = saturate(perceptual_roughness) * (ENV_PREFILTER_MIPS - 1);
    const uint mip0 = (uint)floor(mip_f);
    const uint mip1 = min(mip0 + 1, ENV_PREFILTER_MIPS - 1);
    const uint s0 = max(ENV_CUBE_SIZE >> mip0, 1u);
    const uint s1 = max(ENV_CUBE_SIZE >> mip1, 1u);
    const float3 a = UnpackHalf4(prefilter[base + PrefilterMipOffset(mip0) + CubeTexelIndex(reflection, s0)]).rgb;
    const float3 b = UnpackHalf4(prefilter[base + PrefilterMipOffset(mip1) + CubeTexelIndex(reflection, s1)]).rgb;
    return lerp(a, b, mip_f - mip0);
}

// Reflection Probe 込みの鏡面。プローブの選び方は C++ の SelectReflectionProbe と同じ規則（箱に含まれるうち体積が最小、同体積なら先の番号）で、
// 片方を変えたらもう片方も変える。probe_index は ReflectionProbeCapture のデータ（float4: [0] = 数と、プローブの
// プリフィルタの UAV の番号（uint）、プローブ i は [1+3i] = 箱の中心と Box Projection の有無（w）、[2+3i] = 箱の大きさ、
// [3+3i] = キャプチャの位置）。position を含む箱のうち体積が最も小さいプローブ（SelectReflectionProbe と同じ）を選び、
// Box Projection が有効なら向きを直して、そのプローブのプリフィルタを引く。どの箱にも入らなければ環境のプリフィルタ。
float3 SampleIblSpecularProbes(uint probe_index, uint prefilter_index, float3 position, float3 reflection,
                               float perceptual_roughness)
{
    StructuredBuffer<float4> probes = ResourceDescriptorHeap[probe_index];
    const uint count = asuint(probes[0].x);
    int best = -1;
    float best_volume = 0.0f;
    for (uint i = 0; i < count; ++i)
    {
        const float3 center = probes[1 + 3 * i].xyz;
        const float3 size = probes[2 + 3 * i].xyz;
        if (any(abs(position - center) > 0.5f * size))
        {
            continue;
        }
        const float volume = size.x * size.y * size.z;
        if (best < 0 || volume < best_volume)
        {
            best = (int)i;
            best_volume = volume;
        }
    }
    if (best < 0)
    {
        return SampleIblSpecular(prefilter_index, reflection, perceptual_roughness);
    }
    const float4 center = probes[1 + 3 * best];
    float3 direction = reflection;
    if (center.w > 0.5f)
    {
        direction = BoxProjectDirection(position, reflection, center.xyz, probes[2 + 3 * best].xyz,
                                        probes[3 + 3 * best].xyz);
    }
    return SampleIblSpecular(asuint(probes[0].y), direction, perceptual_roughness, best * PrefilterMipOffset(ENV_PREFILTER_MIPS));
}

// DFG の LUT（x = n_dot_v、y = perceptual roughness。(A, B) を双一次で引く）。
float2 SampleDfg(uint dfg_index, float perceptual_roughness, float n_dot_v)
{
    RWStructuredBuffer<uint> dfg = ResourceDescriptorHeap[dfg_index];
    const float2 p = float2(saturate(n_dot_v), saturate(perceptual_roughness)) * DFG_SIZE - 0.5f;
    const float2 f = frac(p);
    const int2 i0 = clamp((int2)floor(p), 0, (int)DFG_SIZE - 1);
    const int2 i1 = clamp(i0 + 1, 0, (int)DFG_SIZE - 1);
    const float2 a = lerp(UnpackHalf2(dfg[i0.y * DFG_SIZE + i0.x]), UnpackHalf2(dfg[i0.y * DFG_SIZE + i1.x]), f.x);
    const float2 b = lerp(UnpackHalf2(dfg[i1.y * DFG_SIZE + i0.x]), UnpackHalf2(dfg[i1.y * DFG_SIZE + i1.x]), f.x);
    return lerp(a, b, f.y);
}

#endif
