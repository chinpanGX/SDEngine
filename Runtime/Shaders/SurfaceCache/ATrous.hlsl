// SCGI の À-Trous（FR-GI-04）。半解像度の放射照度を、5x5 の B3 スプラインの核と、面の平面からの距離と法線の重みで
// ぼかす。間隔は step（1、2、4、8 と 4 回）。a が 0（空）の画素は混ぜない。
#include "SurfaceCacheResolveCommon.hlsli"

[numthreads(8, 8, 1)] void CSMain(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= output_width || id.y >= output_height)
    {
        return;
    }
    Texture2D<float4> input = ResourceDescriptorHeap[input_srv];
    RWTexture2D<float4> output = ResourceDescriptorHeap[output_uav];
    const uint2 size = uint2(output_width, output_height);
    const float4 center = input.Load(int3(id.xy, 0));
    float3 center_position;
    float3 center_normal;
    if (center.a <= 0.0f || !LoadSurface(ToGuidePixel(int2(id.xy), size), center_position, center_normal))
    {
        output[id.xy] = center;
        return;
    }
    const float kernel[3] = {3.0f / 8.0f, 1.0f / 4.0f, 1.0f / 16.0f};
    float3 sum = 0.0f;
    float weight_sum = 0.0f;
    for (int y = -2; y <= 2; ++y)
    {
        for (int x = -2; x <= 2; ++x)
        {
            const int2 pixel = int2(id.xy) + int2(x, y) * int(step);
            if (any(pixel < 0) || any(pixel >= int2(size)))
            {
                continue;
            }
            const float4 value = input.Load(int3(pixel, 0));
            float3 position;
            float3 normal;
            if (value.a <= 0.0f || !LoadSurface(ToGuidePixel(pixel, size), position, normal))
            {
                continue;
            }
            const float weight = kernel[abs(x)] * kernel[abs(y)] *
                                 GeometryWeight(center_position, center_normal, position, normal);
            sum += value.rgb * weight;
            weight_sum += weight;
        }
    }
    output[id.xy] = float4(weight_sum > 1e-6f ? sum / weight_sum : center.rgb, 1.0f);
}
