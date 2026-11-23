// 影（FR-RND-04）。Directional の CSM（4 枚の D32_FLOAT の配列）と、Point と Spot のシャドウアトラス（4096 x 4096、
// 512 のタイル）を、比較サンプラ（Reverse-Z なので GREATER_EQUAL）の PCF 5 x 5 で引く。カスケードの間のブレンドはしない（D-RND-05）。
// バイアスは影を描く側で掛ける（Normal Bias は ShadowCaster.hlsl、Depth Bias は影の PSO のラスタライザ）。受け手は掛けない。
// 定数の並びは RenderPipeline/Shadows/ShadowConstants.h と同じ。shadow_offset は、リングの中の ShadowConstants の場所。
#ifndef SHADOWS_HLSLI
#define SHADOWS_HLSLI

static const uint SHADOW_CASCADE_VP = 0;
static const uint SHADOW_CASCADE_FAR = 256;
static const uint SHADOW_CASCADE_TEXEL = 272;
static const uint SHADOW_CAMERA_FORWARD = 288;
static const uint SHADOW_COUNTS = 304;  // uint4 カスケードの数、配列の SRV、アトラスの SRV、比較サンプラ
static const uint SHADOW_BIAS = 320;    // float4 未使用 2 つ、1 / アトラスの大きさ（+8）
static const uint SHADOW_TILES = 336;
static const uint SHADOW_TILE_STRIDE = 96;
static const uint NO_SHADOW_INDEX = 0xFFFFFFFF;

float4x4 LoadShadowMatrix(ByteAddressBuffer ring, uint offset)
{
    return float4x4(asfloat(ring.Load4(offset)), asfloat(ring.Load4(offset + 16)), asfloat(ring.Load4(offset + 32)),
                    asfloat(ring.Load4(offset + 48)));
}

float ShadowPcfArray(Texture2DArray<float> map, SamplerComparisonState compare, float2 uv, uint slice,
                     float reference, float2 texel_uv)
{
    float sum = 0.0;
    [unroll] for (int y = -2; y <= 2; ++y)
    {
        [unroll] for (int x = -2; x <= 2; ++x)
        {
            sum += map.SampleCmpLevelZero(compare, float3(uv + float2(x, y) * texel_uv, slice), reference);
        }
    }
    return sum / 25.0;
}

float ShadowPcfAtlas(Texture2D<float> map, SamplerComparisonState compare, float2 uv, float reference,
                     float2 texel_uv)
{
    float sum = 0.0;
    [unroll] for (int y = -2; y <= 2; ++y)
    {
        [unroll] for (int x = -2; x <= 2; ++x)
        {
            sum += map.SampleCmpLevelZero(compare, uv + float2(x, y) * texel_uv, reference);
        }
    }
    return sum / 25.0;
}

// カスケードの選択（FR-RND-04）。ビュー空間の深度が、各カスケードの奥の端（cascade_far）のどれを超えたかを数える。
uint SelectCascadeByDepth(float4 cascade_far, uint cascade_count, float view_depth)
{
    uint cascade = 0;
    [unroll] for (uint c = 0; c < 3; ++c)
    {
        cascade += (c + 1 < cascade_count && view_depth >= cascade_far[c]) ? 1 : 0;
    }
    return cascade;
}

// 世界座標が属するカスケードの番号。影の無いときと、最後のカスケードの奥の端より遠いときは NO_SHADOW_INDEX（CSM の分割の表示用）。
uint SelectCascade(ByteAddressBuffer ring, uint shadow_offset, float3 world_position)
{
    const uint4 counts = ring.Load4(shadow_offset + SHADOW_COUNTS);
    if (counts.x == 0)
    {
        return NO_SHADOW_INDEX;
    }
    const float4 camera_forward = asfloat(ring.Load4(shadow_offset + SHADOW_CAMERA_FORWARD));
    const float view_depth = dot(world_position, camera_forward.xyz) + camera_forward.w;
    const float4 cascade_far = asfloat(ring.Load4(shadow_offset + SHADOW_CASCADE_FAR));
    if (view_depth >= cascade_far[counts.x - 1])
    {
        return NO_SHADOW_INDEX;
    }
    return SelectCascadeByDepth(cascade_far, counts.x, view_depth);
}

// Directional の影。0 で影、1 で光が当たる。カスケードの奥の端より遠い位置と、影の無いときは 1。
float SampleDirectionalShadow(ByteAddressBuffer ring, uint shadow_offset, float3 world_position)
{
    const uint4 counts = ring.Load4(shadow_offset + SHADOW_COUNTS);
    if (counts.x == 0)
    {
        return 1.0;
    }
    const float4 camera_forward = asfloat(ring.Load4(shadow_offset + SHADOW_CAMERA_FORWARD));
    const float view_depth = dot(world_position, camera_forward.xyz) + camera_forward.w;
    const float4 cascade_far = asfloat(ring.Load4(shadow_offset + SHADOW_CASCADE_FAR));
    if (view_depth >= cascade_far[counts.x - 1])
    {
        return 1.0;
    }
    const uint cascade = SelectCascadeByDepth(cascade_far, counts.x, view_depth);
    const float4 clip = mul(float4(world_position, 1.0), LoadShadowMatrix(ring, shadow_offset + SHADOW_CASCADE_VP + cascade * 64));
    const float2 uv = clip.xy * float2(0.5, -0.5) + 0.5;
    if (any(uv < 0.0) || any(uv > 1.0) || clip.z < 0.0 || clip.z > 1.0)
    {
        return 1.0;
    }
    Texture2DArray<float> map = ResourceDescriptorHeap[counts.y];
    SamplerComparisonState compare = SamplerDescriptorHeap[counts.w];
    float width, height, elements;
    map.GetDimensions(width, height, elements);
    return ShadowPcfArray(map, compare, uv, cascade, clip.z, 1.0 / float2(width, height));
}

// Point と Spot の影。shadow_index は PunctualLightGpu の shadow_index。Point は 6 面（+X、-X、+Y、-Y、+Z、-Z）から選ぶ。
float SamplePunctualShadow(ByteAddressBuffer ring, uint shadow_offset, uint shadow_index, bool is_spot,
                           float3 light_position, float3 world_position)
{
    if (shadow_index == NO_SHADOW_INDEX)
    {
        return 1.0;
    }
    uint tile = shadow_index;
    if (!is_spot)
    {
        const float3 d = world_position - light_position;
        const float3 a = abs(d);
        uint face;
        if (a.x >= a.y && a.x >= a.z)
        {
            face = d.x > 0.0 ? 0 : 1;
        }
        else if (a.y >= a.z)
        {
            face = d.y > 0.0 ? 2 : 3;
        }
        else
        {
            face = d.z > 0.0 ? 4 : 5;
        }
        tile += face;
    }
    const uint base = shadow_offset + SHADOW_TILES + tile * SHADOW_TILE_STRIDE;
    const float4 rect = asfloat(ring.Load4(base + 64));  // uv_offset.xy、uv_size、距離 1 でのテクセルの大きさ
    const float4 clip = mul(float4(world_position, 1.0), LoadShadowMatrix(ring, base));
    if (clip.w <= 0.0)
    {
        return 1.0;
    }
    const float3 ndc = clip.xyz / clip.w;
    if (any(abs(ndc.xy) > 1.0) || ndc.z < 0.0 || ndc.z > 1.0)
    {
        return 1.0;
    }
    const uint4 counts = ring.Load4(shadow_offset + SHADOW_COUNTS);
    const float inverse_size = asfloat(ring.Load(shadow_offset + SHADOW_BIAS + 8));
    const float2 tile_uv = ndc.xy * float2(0.5, -0.5) + 0.5;
    // PCF の窓がタイルの外へ出ないように、タイルの中へ寄せる。
    const float margin = 2.5 * inverse_size;
    const float2 atlas_uv = clamp(rect.xy + tile_uv * rect.z, rect.xy + margin, rect.xy + rect.z - margin);
    Texture2D<float> map = ResourceDescriptorHeap[counts.z];
    SamplerComparisonState compare = SamplerDescriptorHeap[counts.w];
    return ShadowPcfAtlas(map, compare, atlas_uv, ndc.z, float2(inverse_size, inverse_size));
}

#endif
