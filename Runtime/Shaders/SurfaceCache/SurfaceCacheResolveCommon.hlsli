#ifndef SURFACE_CACHE_RESOLVE_COMMON_HLSLI
#define SURFACE_CACHE_RESOLVE_COMMON_HLSLI

// Resolve、ATrous、Temporal、Upsample が共有する定数と関数（FR-GI-04）。
// SurfaceCacheCommon.hlsli は cbuffer の名前と並びが違うので include しない。キーの作り方と探し方はそこと同じにする。
#include "SurfaceCacheKey.h"
#include "SurfaceCacheTypes.h"

#include "../GBufferEncoding.hlsli"
#include "../Sh9.hlsli"

// 並びは RenderPipeline/Passes/SurfaceCacheResolvePass.h の SurfaceCacheResolveConstants と同じ。
cbuffer SurfaceCacheResolveConstants : register(b0)
{
    uint input_srv;
    uint output_uav;
    uint depth_srv;
    uint normal_srv;
    uint history_srv;
    uint motion_srv;
    uint patch_table_uav;
    uint sky_sh_index;
    uint frame_ring_index;
    uint frame_ring_offset;
    uint output_width;
    uint output_height;
    uint input_width;
    uint input_height;
    // float3 は 16 バイトの境界をまたげないので、camera_position は 16 バイトの境界から始める。
    uint step;
    float depth_relative_sigma;
    float3 camera_position;
    float clipmap_size;
    float normal_power;
    float temporal_alpha;
    uint history_valid;
    // Upsample で掛ける倍率（Volume の Intensity。FR-GI-05）。
    float intensity;
};

static const uint INVALID_INDEX = 0xffffffffu;
static const uint INVALID_PATCH_SLOT = 0xffffffffu;
// DrawCommon.hlsli の FRAME_INVERSE_VIEW_PROJ と同じ（DrawCommon.hlsli は描画用の cbuffer を持つので include しない）。
static const uint RESOLVE_FRAME_INVERSE_VIEW_PROJ = 128;
// DrawCommon.hlsli の FRAME_JITTER と同じ（float2。画素。左上が原点、y は下向き）。
static const uint RESOLVE_FRAME_JITTER = 320;

// 深度（フル解像度）の大きさ。
uint2 GetGuideSize()
{
    Texture2D<float> depth_texture = ResourceDescriptorHeap[depth_srv];
    uint width;
    uint height;
    depth_texture.GetDimensions(width, height);
    return uint2(width, height);
}

// 出力の画素（size の格子）に対応する、フル解像度の画素。
int2 ToGuidePixel(int2 pixel, uint2 size)
{
    const uint2 guide = GetGuideSize();
    const float2 scale = float2(guide) / float2(size);
    return min(int2((float2(pixel) + 0.5f) * scale), int2(guide) - 1);
}

// フル解像度の画素の、ワールド座標と法線。何も描かれていない画素（Reverse-Z の深度 0）なら false。
bool LoadSurface(int2 guide_pixel, out float3 position, out float3 normal)
{
    position = 0.0f;
    normal = float3(0, 1, 0);
    Texture2D<float> depth_texture = ResourceDescriptorHeap[depth_srv];
    const float depth = depth_texture.Load(int3(guide_pixel, 0));
    if (depth <= 0.0f)
    {
        return false;
    }
    const uint2 guide = GetGuideSize();
    ByteAddressBuffer ring = ResourceDescriptorHeap[frame_ring_index];
    const float4x4 inverse_view_projection =
        float4x4(asfloat(ring.Load4(frame_ring_offset + RESOLVE_FRAME_INVERSE_VIEW_PROJ)),
                 asfloat(ring.Load4(frame_ring_offset + RESOLVE_FRAME_INVERSE_VIEW_PROJ + 16)),
                 asfloat(ring.Load4(frame_ring_offset + RESOLVE_FRAME_INVERSE_VIEW_PROJ + 32)),
                 asfloat(ring.Load4(frame_ring_offset + RESOLVE_FRAME_INVERSE_VIEW_PROJ + 48)));
    // TAA のときは、GBuffer の画素の中心がジッタの分だけずれている。ジッタなしの行列で戻すので、画素の側を
    // 戻す。ずれたままだと、斜めに見る面で位置が面から浮くか埋まり、パッチのレイが面の裏から出る。
    const float2 jitter = asfloat(ring.Load2(frame_ring_offset + RESOLVE_FRAME_JITTER));
    const float2 uv = (float2(guide_pixel) + 0.5f - jitter) / float2(guide);
    const float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    const float4 world = mul(float4(ndc, depth, 1.0f), inverse_view_projection);
    position = world.xyz / world.w;
    Texture2D<float4> gbuffer2 = ResourceDescriptorHeap[normal_srv];
    normal = DecodeNormalOct24(gbuffer2.Load(int3(guide_pixel, 0)).rgb);
    return true;
}

// 中心の面に対する隣の面の重み。面の平面からの距離（カメラからの距離に対する割合）と、法線の向きで決める。
float GeometryWeight(float3 center_position, float3 center_normal, float3 position, float3 normal)
{
    const float distance = max(length(center_position - camera_position), 1e-4f);
    const float plane = abs(dot(position - center_position, center_normal)) / (depth_relative_sigma * distance);
    const float depth_weight = exp(-plane);
    const float normal_weight = pow(saturate(dot(center_normal, normal)), normal_power);
    return depth_weight * normal_weight;
}

// SurfaceCacheCommon.hlsli の FindPatchSlot と同じ探し方。
uint FindResolvePatchSlot(RWStructuredBuffer<PatchEntry> patches, uint64_t key)
{
    const uint hash = HashPatchKey(key);
    const uint mask = GetPatchCapacity(patches) - 1;
    for (uint probe = 0; probe < kMaxProbeCount; ++probe)
    {
        const uint slot = (hash + probe) & mask;
        if (patches[slot].key == key)
        {
            return slot;
        }
        if (patches[slot].reserved == 0)
        {
            return INVALID_PATCH_SLOT;
        }
    }
    return INVALID_PATCH_SLOT;
}

// 空の SH9 の放射照度（パッチが 1 つも無いときの代わり）。表の読み方は TraceCommon.hlsli の SkyRadiance と同じ。
float3 SkyIrradiance(float3 normal)
{
    StructuredBuffer<float4> sky = ResourceDescriptorHeap[sky_sh_index];
    const uint sh_uav_index = asuint(sky[0].x);
    if (sh_uav_index == 0xFFFFFFFFu)
    {
        return 0.0f;
    }
    RWStructuredBuffer<float4> sh = ResourceDescriptorHeap[sh_uav_index];
    float3 coefficients[9];
    for (uint index = 0; index < 9; ++index)
    {
        coefficients[index] = sh[index].rgb * sky[0].y;
    }
    return max(EvaluateSh9Irradiance(coefficients, normal), 0.0f);
}

#endif
