// クラスタードライトの格子（FR-RND-03、D-RND-05）。RenderPipeline/ClusterGrid.h、PunctualLights.h と同じ式と並び。
// 画面を 16 x 9 に等分し、奥行きを near と far のあいだで対数に 24 に分ける。ビュー空間は左手系で +Z が前。
#ifndef CLUSTER_GRID_HLSLI
#define CLUSTER_GRID_HLSLI

static const uint CLUSTER_COUNT_X = 16;
static const uint CLUSTER_COUNT_Y = 9;
static const uint CLUSTER_COUNT_Z = 24;
static const uint CLUSTER_COUNT = CLUSTER_COUNT_X * CLUSTER_COUNT_Y * CLUSTER_COUNT_Z;
// ClusterGrid.h の同名の定数と同じ値。
static const uint MAX_LIGHTS_PER_CLUSTER = 128;
static const uint CLUSTER_DROPPED_OFFSET = 0;
static const uint CLUSTER_COUNTS_OFFSET = 256;
static const uint CLUSTER_INDICES_OFFSET = CLUSTER_COUNTS_OFFSET + CLUSTER_COUNT * 4;

// ClusterConstants（ClusteredLightCullingPass.h）と同じ並び（96 バイト）。
struct ClusterConstants
{
    float4x4 view;
    float tan_half_fov_y;
    float aspect;
    float near_plane;
    float far_plane;
    uint light_count;
    uint max_lights_per_cluster;
    uint screen_width;
    uint screen_height;
};

ClusterConstants LoadClusterConstants(ByteAddressBuffer ring, uint offset)
{
    ClusterConstants constants;
    constants.view = float4x4(asfloat(ring.Load4(offset)), asfloat(ring.Load4(offset + 16)),
                              asfloat(ring.Load4(offset + 32)), asfloat(ring.Load4(offset + 48)));
    const float4 a = asfloat(ring.Load4(offset + 64));
    constants.tan_half_fov_y = a.x;
    constants.aspect = a.y;
    constants.near_plane = a.z;
    constants.far_plane = a.w;
    const uint4 b = ring.Load4(offset + 80);
    constants.light_count = b.x;
    constants.max_lights_per_cluster = b.y;
    constants.screen_width = b.z;
    constants.screen_height = b.w;
    return constants;
}

float ClusterLogStep(ClusterConstants constants)
{
    return log2(constants.far_plane / constants.near_plane) / (float)CLUSTER_COUNT_Z;
}

float ClusterSliceNear(ClusterConstants constants, uint slice)
{
    return constants.near_plane * exp2(ClusterLogStep(constants) * (float)slice);
}

float ClusterSliceFar(ClusterConstants constants, uint slice)
{
    if (slice + 1 >= CLUSTER_COUNT_Z)
    {
        return constants.far_plane;
    }
    return ClusterSliceNear(constants, slice + 1);
}

// ビュー空間の奥行きから、スライスの番号（0〜23）。
uint ComputeClusterSlice(ClusterConstants constants, float view_depth)
{
    const float scale = 1.0 / ClusterLogStep(constants);
    const float depth = max(view_depth, constants.near_plane);
    const float slice = floor(log2(depth) * scale - log2(constants.near_plane) * scale);
    return (uint)clamp(slice, 0.0, (float)(CLUSTER_COUNT_Z - 1));
}

// 画素と奥行きから、クラスタの番号（x + y * 16 + slice * 144）。
uint ComputeClusterIndex(ClusterConstants constants, uint2 pixel, float view_depth)
{
    const uint tile_x = min(pixel.x * CLUSTER_COUNT_X / max(constants.screen_width, 1u), CLUSTER_COUNT_X - 1);
    const uint tile_y = min(pixel.y * CLUSTER_COUNT_Y / max(constants.screen_height, 1u), CLUSTER_COUNT_Y - 1);
    return tile_x + tile_y * CLUSTER_COUNT_X +
           ComputeClusterSlice(constants, view_depth) * (CLUSTER_COUNT_X * CLUSTER_COUNT_Y);
}

// クラスタの 8 つの角を囲む箱（ビュー空間）。
void ComputeClusterBounds(ClusterConstants constants, uint cluster_index, out float3 bounds_min, out float3 bounds_max)
{
    const uint tile_x = cluster_index % CLUSTER_COUNT_X;
    const uint tile_y = (cluster_index / CLUSTER_COUNT_X) % CLUSTER_COUNT_Y;
    const uint slice = cluster_index / (CLUSTER_COUNT_X * CLUSTER_COUNT_Y);
    const float ndc_xs[2] = {-1.0 + 2.0 * (float)tile_x / (float)CLUSTER_COUNT_X,
                             -1.0 + 2.0 * (float)(tile_x + 1) / (float)CLUSTER_COUNT_X};
    const float ndc_ys[2] = {1.0 - 2.0 * (float)tile_y / (float)CLUSTER_COUNT_Y,
                             1.0 - 2.0 * (float)(tile_y + 1) / (float)CLUSTER_COUNT_Y};
    const float depths[2] = {ClusterSliceNear(constants, slice), ClusterSliceFar(constants, slice)};
    bounds_min = float3(1e30, 1e30, 1e30);
    bounds_max = float3(-1e30, -1e30, -1e30);
    [unroll] for (uint d = 0; d < 2; ++d)
    {
        [unroll] for (uint i = 0; i < 2; ++i)
        {
            [unroll] for (uint j = 0; j < 2; ++j)
            {
                const float x = ndc_xs[i] * depths[d] * constants.tan_half_fov_y * constants.aspect;
                const float y = ndc_ys[j] * depths[d] * constants.tan_half_fov_y;
                const float3 corner = float3(x, y, depths[d]);
                bounds_min = min(bounds_min, corner);
                bounds_max = max(bounds_max, corner);
            }
        }
    }
}

#endif
