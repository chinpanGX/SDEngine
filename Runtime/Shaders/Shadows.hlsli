// 影（FR-RND-04）。Directional の CSM（4 枚の D32_FLOAT の配列）と、Point と Spot のシャドウアトラス（4096 x 4096、
// 512 のタイル）を、比較サンプラ（Reverse-Z なので GREATER_EQUAL）の PCF 5 x 5 で引く。カスケードの間のブレンドはしない（D-RND-05）。
// バイアスは受け手の側で掛ける。ワールド座標を、法線の向きに normal_bias テクセル、光の向きに depth_bias テクセル
// 動かしてから、影のクリップ空間に写す（テクセル = その位置での影のテクセルのワールドの大きさ）。
// 定数の並びは RenderPipeline/Shadows/ShadowConstants.h と同じ。shadow_offset は、リングの中の ShadowConstants の場所。
#ifndef SHADOWS_HLSLI
#define SHADOWS_HLSLI

static const uint SHADOW_CASCADE_VP = 0;
static const uint SHADOW_CASCADE_FAR = 256;
static const uint SHADOW_CASCADE_TEXEL = 272;
static const uint SHADOW_CAMERA_FORWARD = 288;
static const uint SHADOW_COUNTS = 304;  // uint4 カスケードの数、配列の SRV、アトラスの SRV、比較サンプラ
static const uint SHADOW_BIAS = 320;    // float4 Directional の深度バイアス、法線バイアス、1 / アトラスの大きさ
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

// Directional の影。0 で影、1 で光が当たる。カスケードの奥の端より遠い位置と、影の無いときは 1。
float SampleDirectionalShadow(ByteAddressBuffer ring, uint shadow_offset, float3 world_position, float3 normal,
                              float3 to_light)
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
    uint cascade = 0;
    [unroll] for (uint c = 0; c < 3; ++c)
    {
        cascade += (c + 1 < counts.x && view_depth >= cascade_far[c]) ? 1 : 0;
    }
    const float texel = asfloat(ring.Load(shadow_offset + SHADOW_CASCADE_TEXEL + cascade * 4));
    const float4 bias = asfloat(ring.Load4(shadow_offset + SHADOW_BIAS));
    const float3 biased = world_position + normal * (bias.y * texel) + to_light * (bias.x * texel);
    const float4 clip = mul(float4(biased, 1.0), LoadShadowMatrix(ring, shadow_offset + SHADOW_CASCADE_VP + cascade * 64));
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
// light_direction は、面から光源へ向かう単位ベクトル。
float SamplePunctualShadow(ByteAddressBuffer ring, uint shadow_offset, uint shadow_index, bool is_spot,
                           float3 light_position, float3 world_position, float3 normal, float3 light_direction)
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
    const float4 bias = asfloat(ring.Load4(base + 80));  // 深度バイアス、法線バイアス
    const float texel = rect.w * length(world_position - light_position);
    const float3 biased = world_position + normal * (bias.y * texel) + light_direction * (bias.x * texel);
    const float4 clip = mul(float4(biased, 1.0), LoadShadowMatrix(ring, base));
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
