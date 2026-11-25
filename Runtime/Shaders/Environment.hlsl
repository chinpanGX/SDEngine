// 環境光の LUT を作る compute（FR-RND-05）。大気の Sky-View から環境キューブを作り、SH9 とプリフィルタと DFG に落とす。
// 起動時と太陽が動いたときだけ走る（キューブは 1 フレームに 1 面ずつ。EnvironmentCubeSchedule）。キューブは 6 面 × size × size の R16G16B16A16_FLOAT（half4 を uint2 に詰めた値）を並べたバッファ（太陽円盤は入れない。
// 太陽の直接光は Directional ライトが受け持つ）。
//
// ルート定数: 0 大気パラメータの SRV  1 キューブの UAV  2 Sky-View の UAV  3 SH9 の UAV  4 プリフィルタの UAV  5 DFG の UAV  6 キューブの先頭の画素  7 プリフィルタの先頭の画素（6、7 は環境では 0）  8 面のコピー元の Scene Color の SRV  9 コピー先の面の番号（ProbeFaceCopyMain だけ）
#include "AtmosphereCommon.hlsli"
#include "Brdf.hlsli"
#include "EnvironmentIbl.hlsli"

cbuffer EnvironmentConstants : register(b0)
{
    uint params_index;
    uint cube_index;
    uint sky_view_index;
    uint sh_index;
    uint prefilter_index;
    uint dfg_index;
    uint cube_base;      // キューブの先頭の画素（Reflection Probe のキャプチャ用。環境は 0）
    uint prefilter_base; // プリフィルタの先頭の画素（同上）
    uint face_source_index; // ProbeFaceCopyMain のコピー元（Scene Color）
    uint face_index;        // CubeMain の作る面、ProbeFaceCopyMain のコピー先の面
};

[numthreads(64, 1, 1)]
void CubeMain(uint3 id : SV_DispatchThreadID)
{
    // 1 回の Dispatch で作る面は face_index の 1 面だけ（FR-TOD-03。面を分けて、1 フレームの負荷を抑える）。
    const uint texels = ENV_CUBE_SIZE * ENV_CUBE_SIZE;
    if (id.x >= texels)
    {
        return;
    }
    StructuredBuffer<float4> p = ResourceDescriptorHeap[params_index];
    RWStructuredBuffer<float4> sky_view = ResourceDescriptorHeap[sky_view_index];
    RWStructuredBuffer<uint2> cube = ResourceDescriptorHeap[cube_index];
    const uint x = id.x % ENV_CUBE_SIZE;
    const uint y = id.x / ENV_CUBE_SIZE;
    const Atmosphere a = LoadAtmosphere(p);
    cube[cube_base + face_index * texels + id.x] = PackHalf4(float4(SkyViewLookup(sky_view, a, CubeTexelDirection(face_index, x, y, ENV_CUBE_SIZE)), 0));
}

// Reflection Probe のキャプチャ: 6 面のカメラで描いた Scene Color（ENV_CUBE_SIZE 四方。露出前の HDR）の 1 面を、キューブの
// face_index 面へ写す。画素 (x, y) は、CubeTexelDirection の面の向きと同じ並びで描いてある。
[numthreads(64, 1, 1)]
void ProbeFaceCopyMain(uint3 id : SV_DispatchThreadID)
{
    const uint texels = ENV_CUBE_SIZE * ENV_CUBE_SIZE;
    if (id.x >= texels)
    {
        return;
    }
    Texture2D<float4> source = ResourceDescriptorHeap[face_source_index];
    RWStructuredBuffer<uint2> cube = ResourceDescriptorHeap[cube_index];
    cube[cube_base + face_index * texels + id.x] =
        PackHalf4(float4(source.Load(int3(id.x % ENV_CUBE_SIZE, id.x / ENV_CUBE_SIZE, 0)).rgb, 0));
}
// スレッド i（i < 9）が係数 i を、全画素の立体角で重み付けした和で求める（ProjectSh9.hlsl と同じ式）。
[numthreads(16, 1, 1)]
void Sh9Main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= 9)
    {
        return;
    }
    RWStructuredBuffer<uint2> cube = ResourceDescriptorHeap[cube_index];
    RWStructuredBuffer<float4> sh = ResourceDescriptorHeap[sh_index];
    float3 sum = 0;
    for (uint t = 0; t < 6 * ENV_CUBE_SIZE * ENV_CUBE_SIZE; ++t)
    {
        const uint face = t / (ENV_CUBE_SIZE * ENV_CUBE_SIZE);
        const uint x = (t % (ENV_CUBE_SIZE * ENV_CUBE_SIZE)) % ENV_CUBE_SIZE;
        const uint y = (t % (ENV_CUBE_SIZE * ENV_CUBE_SIZE)) / ENV_CUBE_SIZE;
        float basis[9];
        Sh9Basis(CubeTexelDirection(face_index, x, y, ENV_CUBE_SIZE), basis);
        sum += UnpackHalf4(cube[t]).rgb * (basis[id.x] * CubeTexelSolidAngle(x, y, ENV_CUBE_SIZE));
    }
    sh[id.x] = float4(sum, 0);
}

float RadicalInverse(uint bits)
{
    bits = (bits << 16u) | (bits >> 16u);
    bits = ((bits & 0x55555555u) << 1u) | ((bits & 0xAAAAAAAAu) >> 1u);
    bits = ((bits & 0x33333333u) << 2u) | ((bits & 0xCCCCCCCCu) >> 2u);
    bits = ((bits & 0x0F0F0F0Fu) << 4u) | ((bits & 0xF0F0F0F0u) >> 4u);
    bits = ((bits & 0x00FF00FFu) << 8u) | ((bits & 0xFF00FF00u) >> 8u);
    return float(bits) * 2.3283064365386963e-10f;
}

// GGX の重要度サンプリング（N = +Z の接空間）。alpha = perceptual_roughness²。
float3 ImportanceSampleGgx(uint i, uint count, float alpha)
{
    const float2 xi = float2((i + 0.5f) / count, RadicalInverse(i));
    const float phi = 2.0f * SH9_PI * xi.x;
    const float cos_theta = sqrt((1.0f - xi.y) / (1.0f + (alpha * alpha - 1.0f) * xi.y));
    const float sin_theta = sqrt(max(1.0f - cos_theta * cos_theta, 0.0f));
    return float3(sin_theta * cos(phi), sin_theta * sin(phi), cos_theta);
}

float3x3 TangentBasis(float3 n)
{
    const float3 up = abs(n.z) < 0.999f ? float3(0, 0, 1) : float3(1, 0, 0);
    const float3 t = normalize(cross(up, n));
    return float3x3(t, cross(n, t), n);
}

// V = N = R と置いた GGX のプリフィルタ。mip m の perceptual roughness は m / (mips - 1)。mip 0 はキューブのまま。
static const uint PREFILTER_SAMPLES = 96;

[numthreads(64, 1, 1)]
void PrefilterMain(uint3 id : SV_DispatchThreadID)
{
    const uint total = PrefilterMipOffset(ENV_PREFILTER_MIPS);
    if (id.x >= total)
    {
        return;
    }
    RWStructuredBuffer<uint2> cube = ResourceDescriptorHeap[cube_index];
    RWStructuredBuffer<uint2> prefilter = ResourceDescriptorHeap[prefilter_index];
    uint mip = 0;
    while (mip + 1 < ENV_PREFILTER_MIPS && id.x >= PrefilterMipOffset(mip + 1))
    {
        ++mip;
    }
    const uint size = max(ENV_CUBE_SIZE >> mip, 1u);
    const uint local = id.x - PrefilterMipOffset(mip);
    const uint face = local / (size * size);
    const uint x = (local % (size * size)) % size;
    const uint y = (local % (size * size)) / size;
    const float3 n = CubeTexelDirection(face, x, y, size);
    if (mip == 0)
    {
        prefilter[prefilter_base + id.x] = cube[cube_base + CubeTexelIndex(n, ENV_CUBE_SIZE)];
        return;
    }
    const float perceptual = (float)mip / (ENV_PREFILTER_MIPS - 1);
    const float alpha = perceptual * perceptual;
    const float3x3 basis = TangentBasis(n);
    float3 sum = 0;
    float weight = 0;
    for (uint i = 0; i < PREFILTER_SAMPLES; ++i)
    {
        const float3 h = mul(ImportanceSampleGgx(i, PREFILTER_SAMPLES, alpha), basis);
        const float3 l = 2.0f * dot(n, h) * h - n;
        const float n_dot_l = dot(n, l);
        if (n_dot_l > 0.0f)
        {
            sum += UnpackHalf4(cube[cube_base + CubeTexelIndex(l, ENV_CUBE_SIZE)]).rgb * n_dot_l;
            weight += n_dot_l;
        }
    }
    prefilter[prefilter_base + id.x] = PackHalf4(float4(sum / max(weight, 1e-4f), 0));
}

// DFG の LUT。x = n_dot_v、y = perceptual roughness。(A, B) は f0 * A + B の鏡面の反射率の積分（Smith 高さ相関）。
[numthreads(8, 8, 1)]
void DfgMain(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= DFG_SIZE || id.y >= DFG_SIZE)
    {
        return;
    }
    RWStructuredBuffer<uint> dfg = ResourceDescriptorHeap[dfg_index];
    const float n_dot_v = max((id.x + 0.5f) / DFG_SIZE, 1e-3f);
    const float perceptual = (id.y + 0.5f) / DFG_SIZE;
    const float roughness = max(perceptual * perceptual, MIN_ROUGHNESS);
    const float3 v = float3(sqrt(1.0f - n_dot_v * n_dot_v), 0.0f, n_dot_v);
    float a = 0;
    float b = 0;
    const uint count = 256;
    for (uint i = 0; i < count; ++i)
    {
        const float3 h = ImportanceSampleGgx(i, count, roughness);
        const float3 l = 2.0f * dot(v, h) * h - v;
        const float n_dot_l = saturate(l.z);
        const float n_dot_h = saturate(h.z);
        const float v_dot_h = saturate(dot(v, h));
        if (n_dot_l > 0.0f)
        {
            // pdf = D * n_dot_h / (4 v_dot_h)。BRDF * n_dot_l / pdf = Vis * 4 * n_dot_l * v_dot_h / n_dot_h（Vis = G / (4 nl nv)）。
            const float vis = VisibilitySmithHeightCorrelated(n_dot_v, n_dot_l, roughness);
            const float g_vis = vis * 4.0f * n_dot_l * v_dot_h / n_dot_h;
            const float fc = pow(1.0f - v_dot_h, 5.0f);
            a += (1.0f - fc) * g_vis;
            b += fc * g_vis;
        }
    }
    dfg[id.y * DFG_SIZE + id.x] = PackHalf2(float2(a / count, b / count));
}
