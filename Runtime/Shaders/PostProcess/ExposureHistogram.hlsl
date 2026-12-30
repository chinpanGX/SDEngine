// 自動露出のヒストグラム（FR-PP-03）。Scene Color の輝度を、掛けてある露出係数で割って放射輝度に戻し、
// 128 ビンの度数（測光の重みを掛けた整数）を数える。1 スレッドが 1 ピクセルを受け持つ。
// カメラの背景の色で塗った画素（深度 0）は数えない。背景の色は、シーンの明るさではないため。
// 空を描くフレームは exclude_background が 0 なので、空の画素は数える。
//
// ルート定数: 0 露出のバッファの UAV  1 Scene Color の SRV  2 幅  3 高さ  4 EV の下限（float）
//             5 EV の上限（float）  6 測光のモード（ExposureMeteringMode）  7 深度の SRV（8 が 0 なら使わない）
//             8 背景の画素を数えないか（0 か 1）
#include "../Exposure.hlsli"

cbuffer HistogramConstants : register(b0)
{
    uint exposure_uav_index;
    uint scene_color_index;
    uint width;
    uint height;
    float ev_min;
    float ev_max;
    int metering_mode;
    uint background_depth_index;
    uint exclude_background;
};

groupshared uint local_bins[EXPOSURE_HISTOGRAM_BIN_COUNT];

[numthreads(16, 16, 1)] void CSMain(uint3 id : SV_DispatchThreadID, uint group_index : SV_GroupIndex)
{
    if (group_index < EXPOSURE_HISTOGRAM_BIN_COUNT)
    {
        local_bins[group_index] = 0;
    }
    GroupMemoryBarrierWithGroupSync();

    RWByteAddressBuffer exposure_buffer = ResourceDescriptorHeap[exposure_uav_index];
    if (id.x < width && id.y < height)
    {
        Texture2D<float4> scene_color = ResourceDescriptorHeap[scene_color_index];
        const float applied = asfloat(exposure_buffer.Load(EXPOSURE_OFFSET_CURRENT));
        const float3 color = scene_color.Load(int3(id.xy, 0)).rgb / (applied > 0.0f ? applied : 1.0f);
        const float luminance = dot(color, float3(0.2126f, 0.7152f, 0.0722f));
        const float u = ((float)id.x + 0.5f) / (float)width;
        const float v = ((float)id.y + 0.5f) / (float)height;
        uint weight = ComputeMeteringWeight(metering_mode, u, v);
        if (exclude_background != 0)
        {
            Texture2D<float> depth_texture = ResourceDescriptorHeap[background_depth_index];
            if (depth_texture.Load(int3(id.xy, 0)) <= 0.0f)
            {
                weight = 0;
            }
        }
        if (weight > 0)
        {
            InterlockedAdd(local_bins[ComputeHistogramBin(luminance, ev_min, ev_max)], weight);
        }
    }
    GroupMemoryBarrierWithGroupSync();

    if (group_index < EXPOSURE_HISTOGRAM_BIN_COUNT && local_bins[group_index] != 0)
    {
        exposure_buffer.InterlockedAdd(EXPOSURE_OFFSET_BINS + group_index * 4, local_bins[group_index]);
    }
}
