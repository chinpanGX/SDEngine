// SCGI のデバッグ表示（FR-DBG-11）。画素の面が入るパッチを、Cell Index / Sample Count / Patch Age の色で出力に上書きする。
// 露出とトーンマップを通さない（色の意味を変えないため）。ポストプロセスのあとに、出力の矩形（ビューポート）へ書く。
#include "SurfaceCacheResolveCommon.hlsli"

// Resolve の系統と同じ定数の並びを使い（LoadSurface を共有するため）、このシェーダが使わない欄に表示の値を入れる。
// 並びは RenderPipeline/Passes/SurfaceCacheDebugViewPass.cpp と同じ。
#define debug_mode step
#define debug_frame_index history_valid
#define debug_encode_srgb output_uav

static const uint DEBUG_CELL_INDEX = 1;
static const uint DEBUG_SAMPLE_COUNT = 2;
static const uint DEBUG_PATCH_AGE = 3;
// Sample Count は 0〜64 を黒から白へ、Patch Age は 0〜300 フレームを青から赤へ（決めたこと 5）。
static const float SAMPLE_COUNT_RANGE = 64.0f;
static const float PATCH_AGE_RANGE = 300.0f;

float4 VSMain(uint id : SV_VertexID, out float2 uv : TEXCOORD0) : SV_Position
{
    uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

float3 LinearToSrgb(float3 c)
{
    // 定数の step（Resolve の欄）が組み込みの step() を隠すので、比較で選ぶ。
    return select(c <= 0.0031308f, c * 12.92f, 1.055f * pow(max(c, 0.0f), 1.0f / 2.4f) - 0.055f);
}

// 画素の面が入るパッチの場所。面が無いか、パッチが無ければ INVALID_PATCH_SLOT。
uint FindPixelPatch(float2 uv, RWStructuredBuffer<PatchEntry> patches)
{
    const uint2 guide = GetGuideSize();
    const int2 guide_pixel = min(int2(uv * float2(guide)), int2(guide) - 1);
    float3 position;
    float3 normal;
    if (!LoadSurface(guide_pixel, position, normal))
    {
        return INVALID_PATCH_SLOT;
    }
    const float3 offset = abs(position - camera_position);
    const uint level = SelectClipmapLevel(max(offset.x, max(offset.y, offset.z)), clipmap_size);
    if (level >= kClipmapLevelCount)
    {
        return INVALID_PATCH_SLOT;
    }
    // SurfaceCacheCommon.hlsli の MakePatchKeyAt と同じキー（Allocate が確保したパッチを指す）。
    const float cell_size = GetPatchCellSize(level, clipmap_size);
    const float3 shifted = position + normal * (cell_size * 0.25f);
    const int3 cell = int3(GetPatchCellCoordinate(shifted.x, cell_size), GetPatchCellCoordinate(shifted.y, cell_size),
                           GetPatchCellCoordinate(shifted.z, cell_size));
    return FindResolvePatchSlot(patches, MakePatchKey(level, cell, SelectNormalOctant(normal.x, normal.y, normal.z)));
}

float4 PSMain(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    RWStructuredBuffer<PatchEntry> patches = ResourceDescriptorHeap[patch_table_uav];
    const uint slot = FindPixelPatch(uv, patches);
    float3 color = 0.0f;
    if (slot != INVALID_PATCH_SLOT)
    {
        const PatchEntry entry = patches[slot];
        if (debug_mode == DEBUG_CELL_INDEX)
        {
            const uint hash = HashPatchKey(entry.key);
            color = float3(hash & 0xff, (hash >> 8) & 0xff, (hash >> 16) & 0xff) / 255.0f;
        }
        else if (debug_mode == DEBUG_SAMPLE_COUNT)
        {
            color = saturate(float(entry.sample_count) / SAMPLE_COUNT_RANGE);
        }
        else if (debug_mode == DEBUG_PATCH_AGE)
        {
            const float age = float(debug_frame_index - min(entry.allocated_frame, debug_frame_index));
            const float t = saturate(age / PATCH_AGE_RANGE);
            color = lerp(float3(0, 0, 1), float3(1, 0, 0), t);
        }
    }
    if (debug_encode_srgb != 0)
    {
        color = LinearToSrgb(color);
    }
    return float4(color, 1.0f);
}
