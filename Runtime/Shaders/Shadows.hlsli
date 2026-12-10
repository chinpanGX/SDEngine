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
static const uint SHADOW_BIAS = 320;    // uint Directional のフィルタ、float PCSS の tan(視直径)（+4）、1 / アトラスの大きさ（+8）、
                                        // uint Directional の PCF の窓の半径（+12）
static const uint SHADOW_TILES = 336;
static const uint SHADOW_TILE_STRIDE = 96;
static const uint NO_SHADOW_INDEX = 0xFFFFFFFF;

float4x4 LoadShadowMatrix(ByteAddressBuffer ring, uint offset)
{
    return float4x4(asfloat(ring.Load4(offset)), asfloat(ring.Load4(offset + 16)), asfloat(ring.Load4(offset + 32)),
                    asfloat(ring.Load4(offset + 48)));
}

// radius は窓の半径（テクセル。0 でフィルタ無し、2 で 5 x 5）。既定の 2 は、展開したループのまま引く。
float ShadowPcfArray(Texture2DArray<float> map, SamplerComparisonState compare, float2 uv, uint slice,
                     float reference, float2 texel_uv, int radius)
{
    float sum = 0.0;
    if (radius != 2)
    {
        [loop] for (int v = -radius; v <= radius; ++v)
        {
            [loop] for (int u = -radius; u <= radius; ++u)
            {
                sum += map.SampleCmpLevelZero(compare, float3(uv + float2(u, v) * texel_uv, slice), reference);
            }
        }
        const float side = float(radius * 2 + 1);
        return sum / (side * side);
    }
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

// PCSS（FR-RND-09。Directional だけ）。ShadowSettings の pcss_blocker_samples、pcss_filter_samples と同じ数。
static const uint DIRECTIONAL_FILTER_PCSS = 1;
static const uint PCSS_BLOCKER_SAMPLES = 16;
static const uint PCSS_FILTER_SAMPLES = 32;
// 遮蔽物の探索とフィルタの半径の上限と下限（テクセル）。下限は PCF 5 x 5 の窓の半径に近い値。
static const float PCSS_MAX_RADIUS_TEXELS = 32.0;
static const float PCSS_MIN_RADIUS_TEXELS = 1.5;
// 単位円の中のポアソン円盤の 32 点（x の順に並ぶ）。遮蔽物の探索は、円盤の全体に散るように 1 つおきの 16 点を使う。
static const float2 PCSS_POISSON[32] = {
    float2(-0.975402, -0.0711386), float2(-0.920347, -0.41142),  float2(-0.883908, 0.217872),
    float2(-0.884518, 0.568041),   float2(-0.811945, 0.90521),   float2(-0.792474, -0.779962),
    float2(-0.614856, 0.386578),   float2(-0.580859, -0.208777), float2(-0.53795, 0.716666),
    float2(-0.515427, 0.0899991),  float2(-0.454634, -0.707938), float2(-0.420942, 0.991272),
    float2(-0.261147, 0.588488),   float2(-0.211219, 0.114841),  float2(-0.146336, -0.259194),
    float2(-0.139439, -0.888668),  float2(0.0116886, 0.326395),  float2(0.0380566, 0.625477),
    float2(0.0625935, -0.50853),   float2(0.125584, 0.0469069),  float2(0.169469, -0.997253),
    float2(0.320597, 0.291055),    float2(0.359172, -0.633717),  float2(0.435713, -0.250832),
    float2(0.507797, -0.916562),   float2(0.545763, 0.730216),   float2(0.56859, 0.11655),
    float2(0.743156, -0.505173),   float2(0.736442, -0.189734),  float2(0.843562, 0.357036),
    float2(0.865413, 0.763726),    float2(0.872005, -0.927)};

// 遮蔽物の平均の深度（影のクリップ空間の z。Reverse-Z なので光に近いほど大きい）。遮蔽物が無ければ -1。
// receiver_bias より光に近いものだけを遮蔽物にする（光に対して傾いた受け手の面の自分の標本を数えないため）。
float PcssBlockerSearch(Texture2DArray<float> map, float2 uv, uint slice, float reference, float radius_texels,
                        float2 size, float receiver_bias)
{
    float sum = 0.0;
    float count = 0.0;
    [unroll] for (uint i = 0; i < PCSS_BLOCKER_SAMPLES; ++i)
    {
        const float2 texel = clamp(uv * size + PCSS_POISSON[i * 2] * radius_texels, 0.0, size - 1.0);
        const float depth = map.Load(int4(int2(texel), slice, 0));
        if (depth > reference + receiver_bias)
        {
            sum += depth;
            count += 1.0;
        }
    }
    return count > 0.0 ? sum / count : -1.0;
}

// 半影の幅（テクセル）。(受け手の深度 - 遮蔽物の平均深度)（m）× tan(視直径) を、カスケードの 1 テクセルの大きさで割る。
// depth_per_meter は、影のクリップ空間の z の 1 m あたりの変化（正射影なので一定）。
float PcssPenumbraWidth(float reference, float blocker_depth, float depth_per_meter, float tan_angular_diameter,
                        float texel_meters)
{
    const float distance_meters = max(blocker_depth - reference, 0.0) / depth_per_meter;
    return distance_meters * tan_angular_diameter / texel_meters;
}

// 半影の幅に合わせた大きさのフィルタで引く PCSS。0 で影、1 で光が当たる。
float SampleCascadedShadowPcss(Texture2DArray<float> map, SamplerComparisonState compare, float2 uv, uint slice,
                               float reference, float2 size, float depth_per_meter, float tan_angular_diameter,
                               float texel_meters)
{
    // 受け手から光の側の近い面までの距離で、遮蔽物があり得る範囲の半影の幅を見積もり、探索の半径にする。
    const float search = clamp(PcssPenumbraWidth(reference, 1.0, depth_per_meter, tan_angular_diameter,
                                                 texel_meters) * 0.5, PCSS_MIN_RADIUS_TEXELS, PCSS_MAX_RADIUS_TEXELS);
    // shortcut: 受け手の面が光に 45° まで傾いた分だけを除く（探索の半径の距離 = 深さの差）。より斜めの面は半影が狭めに出る。
    // 面の法線を受け取るようにしたら、受け手の平面の深度の傾きで除く形に替える。
    const float receiver_bias = search * texel_meters * depth_per_meter;
    const float blocker = PcssBlockerSearch(map, uv, slice, reference, search, size, receiver_bias);
    // 除いたあとに遮蔽物が無いとき（接地部のすぐ近くの遮蔽物を含む）は、いちばん小さいフィルタで引く。
    const float radius = blocker < 0.0 ? PCSS_MIN_RADIUS_TEXELS
                                       : clamp(PcssPenumbraWidth(reference, blocker, depth_per_meter,
                                                                 tan_angular_diameter, texel_meters) * 0.5,
                                               PCSS_MIN_RADIUS_TEXELS, PCSS_MAX_RADIUS_TEXELS);
    const float2 texel_uv = 1.0 / size;
    float sum = 0.0;
    [unroll] for (uint i = 0; i < PCSS_FILTER_SAMPLES; ++i)
    {
        sum += map.SampleCmpLevelZero(compare, float3(uv + PCSS_POISSON[i] * radius * texel_uv, slice), reference);
    }
    return sum / float(PCSS_FILTER_SAMPLES);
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
    const float4x4 cascade_matrix = LoadShadowMatrix(ring, shadow_offset + SHADOW_CASCADE_VP + cascade * 64);
    const float4 clip = mul(float4(world_position, 1.0), cascade_matrix);
    const float2 uv = clip.xy * float2(0.5, -0.5) + 0.5;
    if (any(uv < 0.0) || any(uv > 1.0) || clip.z < 0.0 || clip.z > 1.0)
    {
        return 1.0;
    }
    Texture2DArray<float> map = ResourceDescriptorHeap[counts.y];
    SamplerComparisonState compare = SamplerDescriptorHeap[counts.w];
    float width, height, elements;
    map.GetDimensions(width, height, elements);
    if (ring.Load(shadow_offset + SHADOW_BIAS) == DIRECTIONAL_FILTER_PCSS)
    {
        const float depth_per_meter = length(float3(cascade_matrix[0][2], cascade_matrix[1][2], cascade_matrix[2][2]));
        const float tan_angular_diameter = asfloat(ring.Load(shadow_offset + SHADOW_BIAS + 4));
        const float texel_meters = asfloat(ring.Load(shadow_offset + SHADOW_CASCADE_TEXEL + cascade * 4));
        return SampleCascadedShadowPcss(map, compare, uv, cascade, clip.z, float2(width, height), depth_per_meter,
                                        tan_angular_diameter, texel_meters);
    }
    return ShadowPcfArray(map, compare, uv, cascade, clip.z, 1.0 / float2(width, height),
                          int(ring.Load(shadow_offset + SHADOW_BIAS + 12)));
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
