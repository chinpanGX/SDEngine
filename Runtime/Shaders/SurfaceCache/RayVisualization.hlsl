// SCGI のレイの可視化（FR-DBG-11）。選んだ画素の面が入るパッチから、最後の Trace と同じ乱数で出したレイを、
// 当たった点までの線（画面で幅のある四角）で出力に重ねる。当たらなかったレイは 2 m の長さで別の色にする。
// 露出とトーンマップを通さない。ポストプロセスのあとに、出力の矩形（ビューポート）へ書く。
#include "../Raytracing/RaytracingCommon.hlsli"
#include "../PathTracer/PathTracerRandom.h"
#include "SurfaceCacheCommon.hlsli"
#include "SurfaceCacheRaytracing.hlsli"
#include "../GBufferEncoding.hlsli"

// Trace と同じ定数の並びを使い（乱数と TraceClosest を共有するため）、このシェーダが使わない欄に表示の値を入れる。
// 並びは RenderPipeline/Passes/SurfaceCacheDebugViewPass.cpp の AddRayPass と同じ。
#define ray_depth_srv counter_uav
#define ray_normal_srv update_list_uav
#define ray_frame_ring_index sample_buffer_srv
#define ray_frame_ring_offset sample_total
// 下位 16 bit が X、上位 16 bit が Y。選んだ画素は出力の矩形の中の座標。
#define ray_selected_pixel mode
#define ray_output_origin light_count
#define ray_output_size light_table_index
#define ray_encode_srgb patch_budget

// 線の本数の上限（Draw の頂点数は MAX_RAY_LINES x VERTICES_PER_LINE）。
static const uint MAX_RAY_LINES = 64;
static const uint VERTICES_PER_LINE = 6;
static const float MISS_LENGTH = 2.0f;
// 線の半分の幅（出力の画素）。
static const float LINE_HALF_WIDTH = 1.0f;
// 深度テストの許し（Reverse-Z の深度の比）。レイの根元は面の上にあり、深度の解像度とジッタで面に埋もれないように。
static const float DEPTH_TOLERANCE = 0.995f;
static const float3 HIT_COLOR = float3(1, 1, 0);
static const float3 MISS_COLOR = float3(0, 1, 1);
// DrawCommon.hlsli の FRAME_VIEW_PROJ と FRAME_INVERSE_VIEW_PROJ と同じ（DrawCommon.hlsli は描画用の cbuffer を持つので
// include しない）。
static const uint RAY_FRAME_VIEW_PROJ = 0;
static const uint RAY_FRAME_INVERSE_VIEW_PROJ = 128;
// DrawCommon.hlsli の FRAME_JITTER と同じ（float2。画素。左上が原点、y は下向き）。
static const uint RAY_FRAME_JITTER = 320;

struct LineVertex
{
    float4 position : SV_Position;
    float3 color : COLOR0;
};

uint2 UnpackPair(uint value)
{
    return uint2(value & 0xffffu, value >> 16);
}

float4x4 LoadRingMatrix(uint offset)
{
    ByteAddressBuffer ring = ResourceDescriptorHeap[ray_frame_ring_index];
    const uint base = ray_frame_ring_offset + offset;
    return float4x4(asfloat(ring.Load4(base)), asfloat(ring.Load4(base + 16)), asfloat(ring.Load4(base + 32)),
                    asfloat(ring.Load4(base + 48)));
}

// 出力の矩形の中の uv に対応する、深度（フル解像度）の画素。
int2 ToDepthPixel(float2 uv)
{
    Texture2D<float> depth_texture = ResourceDescriptorHeap[ray_depth_srv];
    uint2 size;
    depth_texture.GetDimensions(size.x, size.y);
    return clamp(int2(uv * float2(size)), int2(0, 0), int2(size) - 1);
}

// 選んだ画素の面が入るパッチ。面が無いか、パッチが無ければ INVALID_PATCH_SLOT。
uint FindSelectedPatch(RWStructuredBuffer<PatchEntry> patches)
{
    const float2 output_size = float2(max(UnpackPair(ray_output_size), uint2(1, 1)));
    const float2 selected_uv = (float2(UnpackPair(ray_selected_pixel)) + 0.5f) / output_size;
    if (any(selected_uv >= 1.0f))
    {
        return INVALID_PATCH_SLOT;
    }
    const int2 pixel = ToDepthPixel(selected_uv);
    Texture2D<float> depth_texture = ResourceDescriptorHeap[ray_depth_srv];
    const float depth = depth_texture.Load(int3(pixel, 0));
    if (depth <= 0.0f)
    {
        return INVALID_PATCH_SLOT;
    }
    // SurfaceCacheResolveCommon.hlsli の LoadSurface と同じ復元。TAA のジッタも同じく画素の側で戻す。
    // 戻さないと、斜めの面やセルの境目で、Resolve と違うパッチのキーになる。
    uint2 guide;
    depth_texture.GetDimensions(guide.x, guide.y);
    ByteAddressBuffer ring = ResourceDescriptorHeap[ray_frame_ring_index];
    const float2 jitter = asfloat(ring.Load2(ray_frame_ring_offset + RAY_FRAME_JITTER));
    const float2 uv = (float2(pixel) + 0.5f - jitter) / float2(guide);
    const float4 world =
        mul(float4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, depth, 1.0f), LoadRingMatrix(RAY_FRAME_INVERSE_VIEW_PROJ));
    Texture2D<float4> gbuffer2 = ResourceDescriptorHeap[ray_normal_srv];
    const float3 normal = DecodeNormalOct24(gbuffer2.Load(int3(pixel, 0)).rgb);
    const uint64_t key = MakePatchKeyAt(world.xyz / world.w, normal);
    return key == EMPTY_PATCH_KEY ? INVALID_PATCH_SLOT : FindPatchSlot(patches, key);
}

LineVertex VSMain(uint id : SV_VertexID)
{
    // 描かない頂点は 1 点に重ねる（面積 0 の三角形はラスタライズされない）。
    LineVertex output;
    output.position = float4(0, 0, 0, 1);
    output.color = 0.0f;
    RWStructuredBuffer<PatchEntry> patches = ResourceDescriptorHeap[patch_table_uav];
    const uint slot = FindSelectedPatch(patches);
    if (slot == INVALID_PATCH_SLOT)
    {
        return output;
    }
    const PatchEntry entry = patches[slot];
    if (entry.sample_count == 0)
    {
        return output;
    }
    // Trace.hlsl と同じレイの数（Trace は sample_count を足す前の値で Warm Up を選ぶ）。
    const uint normal_rays = ray_count & RAY_COUNT_MASK;
    const uint warm_up_rays = ray_count >> RAY_COUNT_SHIFT;
    const uint rays =
        min(max(entry.sample_count - 1 < WARM_UP_SAMPLE_THRESHOLD ? warm_up_rays : normal_rays, 1u), MAX_RAY_LINES);
    const uint ray_index = id / VERTICES_PER_LINE;
    if (ray_index >= rays)
    {
        return output;
    }

    // Trace.hlsl の CSMain と同じ原点と向き（最後に Trace したフレームの乱数）。
    RWStructuredBuffer<PatchGeometry> geometry = ResourceDescriptorHeap[geometry_uav];
    const PatchGeometry patch_point = geometry[slot];
    float3 tangent;
    float3 bitangent;
    MakeBasis(patch_point.normal, tangent, bitangent);
    const float3 origin = patch_point.position + patch_point.normal * RAY_OFFSET;
    uint random = PcgHash(MakeSampleSeed(slot, entry.last_traced_frame, ray_index, seed));
    const float u1 = NextRandomFloat(random);
    const float u2 = NextRandomFloat(random);
    const float3 local = SampleCosine(u1, u2);
    const float3 direction = normalize(tangent * local.x + bitangent * local.y + patch_point.normal * local.z);
    RaytracingAccelerationStructure scene = ResourceDescriptorHeap[tlas_index];
    const SurfaceHit hit = TraceClosest(scene, origin, direction);
    const float3 end = hit.valid ? hit.position : origin + direction * MISS_LENGTH;

    const float4x4 view_projection = LoadRingMatrix(RAY_FRAME_VIEW_PROJ);
    const float4 start_clip = mul(float4(origin, 1.0f), view_projection);
    float4 end_clip = mul(float4(end, 1.0f), view_projection);
    const float near_w = 1e-4f;
    if (start_clip.w <= near_w)
    {
        return output;
    }
    if (end_clip.w <= near_w)
    {
        // カメラの後ろへ抜ける線は、カメラの手前で切る。
        end_clip = lerp(start_clip, end_clip, (start_clip.w - near_w) / (start_clip.w - end_clip.w));
    }

    // 線を画面で一定の幅の四角（三角形 2 つ）にする。corner は (端点, 横の向き)。
    static const float2 corners[VERTICES_PER_LINE] = {float2(0, -1), float2(0, 1), float2(1, -1),
                                                      float2(1, -1), float2(0, 1), float2(1, 1)};
    const float2 corner = corners[id % VERTICES_PER_LINE];
    const float2 output_size = float2(max(UnpackPair(ray_output_size), uint2(1, 1)));
    const float2 delta = (end_clip.xy / end_clip.w - start_clip.xy / start_clip.w) * output_size;
    const float2 along = dot(delta, delta) > 1e-8f ? normalize(delta) : float2(1, 0);
    const float2 side = float2(-along.y, along.x) * LINE_HALF_WIDTH * 2.0f / output_size;
    const float4 clip = lerp(start_clip, end_clip, corner.x);
    output.position = clip + float4(side * corner.y * clip.w, 0, 0);
    output.color = hit.valid ? HIT_COLOR : MISS_COLOR;
    return output;
}

float3 LinearToSrgb(float3 c)
{
    return lerp(1.055f * pow(max(c, 0.0f), 1.0f / 2.4f) - 0.055f, c * 12.92f, step(c, 0.0031308f));
}

float4 PSMain(LineVertex input) : SV_Target
{
    // 面の奥にある線を捨てる（深度は出力より低い解像度のことがあるので、深度の画素へ写して比べる）。
    const float2 uv = (input.position.xy - float2(UnpackPair(ray_output_origin))) /
                      float2(max(UnpackPair(ray_output_size), uint2(1, 1)));
    Texture2D<float> depth_texture = ResourceDescriptorHeap[ray_depth_srv];
    if (input.position.z < depth_texture.Load(int3(ToDepthPixel(uv), 0)) * DEPTH_TOLERANCE)
    {
        discard;
    }
    return float4(ray_encode_srgb != 0 ? LinearToSrgb(input.color) : input.color, 1.0f);
}
