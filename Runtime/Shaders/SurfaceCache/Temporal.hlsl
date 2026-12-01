// SCGI の時間方向の混ぜ合わせ（FR-GI-04）。履歴の UV は uv - motion（TemporalAA.hlsli の ComputeHistoryUv と同じ）。
// 今のフレームを temporal_alpha の割合で混ぜる。画面の外と、空だった履歴は捨てる。
#include "SurfaceCacheResolveCommon.hlsli"
#include "../TemporalAA.hlsli"

[numthreads(8, 8, 1)] void CSMain(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= output_width || id.y >= output_height)
    {
        return;
    }
    Texture2D<float4> input = ResourceDescriptorHeap[input_srv];
    RWTexture2D<float4> output = ResourceDescriptorHeap[output_uav];
    const float4 current = input.Load(int3(id.xy, 0));
    if (current.a <= 0.0f || history_valid == 0)
    {
        output[id.xy] = current;
        return;
    }
    const uint2 size = uint2(output_width, output_height);
    float2 motion = 0.0f;
    if (motion_srv != INVALID_INDEX)
    {
        Texture2D<float2> motion_texture = ResourceDescriptorHeap[motion_srv];
        motion = motion_texture.Load(int3(ToGuidePixel(int2(id.xy), size), 0));
    }
    const float2 uv = (float2(id.xy) + 0.5f) / float2(size);
    const float2 history_uv = ComputeHistoryUv(uv, motion);
    if (any(history_uv < 0.0f) || any(history_uv >= 1.0f))
    {
        output[id.xy] = current;
        return;
    }
    // shortcut: 履歴は最も近い画素を読む（双線形にせず、深度で棄却もしない）、動くカメラでにじみが目立てば足す。
    Texture2D<float4> history = ResourceDescriptorHeap[history_srv];
    const float4 previous = history.Load(int3(int2(history_uv * float2(size)), 0));
    if (previous.a <= 0.0f)
    {
        output[id.xy] = current;
        return;
    }
    output[id.xy] = float4(lerp(previous.rgb, current.rgb, temporal_alpha), 1.0f);
}
