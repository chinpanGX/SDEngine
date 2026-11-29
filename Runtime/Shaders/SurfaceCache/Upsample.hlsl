// SCGI のアップサンプル（FR-GI-04）。半解像度の放射照度を、フル解像度の深度と法線を見た joint bilateral で広げる。
// 出力（フル解像度）を Deferred Lighting が読み、rgb / PI を間接拡散の放射輝度（アルベドを掛ける前）として使う。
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
    const uint2 coarse_size = uint2(input_width, input_height);
    float3 center_position;
    float3 center_normal;
    if (!LoadSurface(ToGuidePixel(int2(id.xy), size), center_position, center_normal))
    {
        output[id.xy] = 0.0f;
        return;
    }
    const float2 coarse = (float2(id.xy) + 0.5f) * float2(coarse_size) / float2(size) - 0.5f;
    const int2 base = int2(floor(coarse));
    const float2 fraction = coarse - float2(base);
    float3 sum = 0.0f;
    float weight_sum = 0.0f;
    float4 nearest = 0.0f;
    float nearest_weight = -1.0f;
    for (uint corner = 0; corner < 4; ++corner)
    {
        const int2 corner_offset = int2(corner & 1, corner >> 1);
        const int2 pixel = clamp(base + corner_offset, int2(0, 0), int2(coarse_size) - 1);
        const float4 value = input.Load(int3(pixel, 0));
        float3 position;
        float3 normal;
        if (value.a <= 0.0f || !LoadSurface(ToGuidePixel(pixel, coarse_size), position, normal))
        {
            continue;
        }
        const float2 axis_weight = lerp(1.0f - fraction, fraction, float2(corner_offset));
        const float geometry = GeometryWeight(center_position, center_normal, position, normal);
        const float weight = axis_weight.x * axis_weight.y * geometry;
        sum += value.rgb * weight;
        weight_sum += weight;
        if (geometry > nearest_weight)
        {
            nearest_weight = geometry;
            nearest = value;
        }
    }
    // 4 つとも別の面なら、いちばん近い面の値を使う（縁に黒い線を出さない）。
    // Volume の Intensity は出力にだけ掛ける（履歴と Temporal には掛けない）。
    output[id.xy] = float4((weight_sum > 1e-6f ? sum / weight_sum : nearest.rgb) * intensity, 1.0f);
}
