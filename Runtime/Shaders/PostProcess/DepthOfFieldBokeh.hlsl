// Bokeh の被写界深度。手前と奥の両方を、絞りの羽根の形のカーネルでぼかす。
// 出典: Unity Post-processing Stack v1（v1 ブランチ 933df23、MIT License）の DepthOfField.cginc、DiskKernels.cginc、
// Uber.shader の被写界深度の合成。絞りの羽根の形は、正多角形の式から組み立てた自前の設計。
// 段: 半分の解像度で符号付きの CoC（UV の高さの単位、負が手前）と色を作る。円盤の点で奥と手前を分けて集める。
// テントでならす。元の解像度で混ぜる。

#include "Sampling.hlsli"

cbuffer DepthOfFieldBokehConstants : register(b0)
{
    uint source_index;  // 読む色
    uint depth_index;   // Reverse-Z
    uint blur_index;    // Composite が読む、ぼかした色
    uint source_width;  // 読む色の大きさ
    uint source_height;
    float camera_near;
    float camera_far;
    float focus_distance;
    float max_coc;         // (A * F) / (P - F)
    float max_radius;      // CoC の上限（UV の高さの単位）
    float rcp_aspect;      // 高さ / 幅
    float blade_count;
    float blade_curvature; // 羽根の形の式の指数（1 - Blade Curvature）
    float blade_rotation;  // ラジアン
};

static const float DOF_PI = 3.14159265;
// 円盤の点の並び。出典の DiskKernels.cginc の 43 点の表（中心と 3 つの輪。輪 r は 7r 点）と同じ点を、式で作る。
static const int DISK_RING_COUNT = 3;
static const int DISK_POINTS_ON_FIRST_RING = 7;
static const float DISK_POINT_COUNT = 43.0;

float4 VSMain(uint id : SV_VertexID, out float2 uv : TEXCOORD0) : SV_Position
{
    uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

// Reverse-Z の深度から、カメラからの距離へ。
float EyeDistance(float device_depth)
{
    return camera_near * camera_far / (camera_near + device_depth * (camera_far - camera_near));
}

// 符号付きの CoC。薄レンズの式 (z - P) / z に、レンズの係数を掛ける。上限の半径で切る。
float SignedCoc(float device_depth)
{
    float eye = EyeDistance(device_depth);
    float lens_coc = (eye - focus_distance) / eye * max_coc;
    return clamp(lens_coc, -1.0, 1.0) * max_radius;
}

// 絞りの形の、角度 angle の向きの半径（円なら 1）。
// 正多角形の辺までの距離は、辺の中点からの角度を a とすると cos(pi / n) / cos(a)。
// Blade Curvature で、多角形（指数 1）から円（指数 0）へ、指数で寄せる。
float ApertureRadius(float angle)
{
    float sector = 2.0 * DOF_PI / blade_count;
    float from_edge_center = angle - sector * floor(angle / sector + 0.5);
    float polygon = cos(0.5 * sector) / cos(from_edge_center);
    return pow(polygon, blade_curvature);
}

float MaxChannel(float3 c)
{
    return max(c.r, max(c.g, c.b));
}

float4 PrefilterPS(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D<float4> source = ResourceDescriptorHeap[source_index];
    Texture2D<float> depth_texture = ResourceDescriptorHeap[depth_index];
    int2 first = int2(position.xy) * 2;
    int2 limit = int2(source_width, source_height) - 1;

    float3 weighted_color = float3(0.0, 0.0, 0.0);
    float weight_total = 0.0;
    float nearest_coc = 1e9;
    float farthest_coc = -1e9;
    [unroll] for (int i = 0; i < 4; ++i)
    {
        int2 p = min(first + int2(i & 1, i >> 1), limit);
        float3 c = source.Load(int3(p, 0)).rgb;
        float coc = SignedCoc(depth_texture.Load(int3(p, 0)));
        // 明るい画素ほど軽くして、ちらつきを抑える。出典と違い、CoC は重みに入れない（下で掛ける）。
        float w = 1.0 / (MaxChannel(c) + 1.0);
        weighted_color += c * w;
        weight_total += w;
        nearest_coc = min(nearest_coc, coc);
        farthest_coc = max(farthest_coc, coc);
    }
    float3 average = weighted_color / weight_total;
    // 4 つのうち、絶対値のいちばん大きい CoC を残す。
    float coc = -nearest_coc > farthest_coc ? nearest_coc : farthest_coc;
    // ピントの合った所（CoC が、この段の 2 texel 未満）の色が、ぼけに混ざらないように弱める。
    float half_texel_y = 2.0 / source_height;
    average *= smoothstep(0.0, half_texel_y * 2.0, abs(coc));
    return float4(average, coc);
}

float4 BlurPS(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D<float4> source = ResourceDescriptorHeap[source_index];
    float texel_y = 1.0 / source_height;
    float margin = texel_y * 2.0; // 重みをなだらかに切る幅
    float4 center = source.Load(int3(int2(position.xy), 0));

    float4 far_sum = float4(0.0, 0.0, 0.0, 0.0);  // 奥のぼけ
    float4 near_sum = float4(0.0, 0.0, 0.0, 0.0); // 手前のぼけ
    for (int ring = 0; ring <= DISK_RING_COUNT; ++ring)
    {
        // 輪 0 は中心の 1 点。外の輪ほど点を増やして、点の密度をそろえる。
        int point_count = max(ring * DISK_POINTS_ON_FIRST_RING, 1);
        float bias = 1.0 / DISK_POINTS_ON_FIRST_RING;
        float ring_radius = ring == 0 ? 0.0 : (ring + bias) / (DISK_RING_COUNT + bias);
        for (int index = 0; index < point_count; ++index)
        {
            float angle = 2.0 * DOF_PI * index / point_count;
            float2 direction = float2(cos(angle - blade_rotation), sin(angle - blade_rotation));
            float2 displacement = direction * (ring_radius * ApertureRadius(angle) * max_radius);
            float reach = length(displacement);
            float4 tap = center;
            if (ring > 0)
            {
                tap = SampleBilinear(source, uv + float2(displacement.x * rcp_aspect, displacement.y));
            }

            // 奥: 中心と点の CoC の小さい方を使う。その CoC の円が、点までの距離に届くときだけ足す。
            float far_coc = max(min(center.a, tap.a), 0.0);
            float far_weight = saturate((far_coc - reach + margin) / margin);
            // 手前: 点の CoC の円が中心に届くときだけ足す。ピントの合った所は、Prefilter で暗くしてあるので除く。
            float near_weight = saturate((-tap.a - reach + margin) / margin) * step(texel_y, -tap.a);

            far_sum += float4(tap.rgb, 1.0) * far_weight;
            near_sum += float4(tap.rgb, 1.0) * near_weight;
        }
    }
    far_sum.rgb /= far_sum.a + (far_sum.a == 0.0 ? 1.0 : 0.0);
    near_sum.rgb /= near_sum.a + (near_sum.a == 0.0 ? 1.0 : 0.0);
    // 手前のぼけが覆う割合。重みの合計を、円盤の面積の比で割合にする。
    float near_alpha = saturate(near_sum.a * DOF_PI / DISK_POINT_COUNT);
    return float4(lerp(far_sum.rgb, near_sum.rgb, near_alpha), near_alpha);
}

// 4 回の双線形で、9 点のテントをかける。
float4 PostfilterPS(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D<float4> source = ResourceDescriptorHeap[source_index];
    float2 half_texel = 0.5 / float2(source_width, source_height);
    float4 sum = float4(0.0, 0.0, 0.0, 0.0);
    [unroll] for (int i = 0; i < 4; ++i)
    {
        float2 corner = float2(i & 1, i >> 1) * 2.0 - 1.0;
        sum += SampleBilinear(source, uv + corner * half_texel);
    }
    return sum * 0.25;
}

float4 CompositePS(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D<float4> source = ResourceDescriptorHeap[source_index];
    Texture2D<float> depth_texture = ResourceDescriptorHeap[depth_index];
    Texture2D<float4> blur = ResourceDescriptorHeap[blur_index];
    int2 pixel = int2(position.xy);
    float4 sharp = source.Load(int3(pixel, 0));
    float4 blurred = SampleBilinear(blur, uv);
    float coc = SignedCoc(depth_texture.Load(int3(pixel, 0)));
    // 奥のぼけの割合は、元の解像度の CoC が 2 texel から 4 texel になる間で上げる。
    float texel_y = 1.0 / source_height;
    float far_alpha = smoothstep(texel_y * 2.0, texel_y * 4.0, coc);
    // 奥と手前のどちらかが覆う割合。
    float alpha = far_alpha + blurred.a - far_alpha * blurred.a;
    return float4(lerp(sharp.rgb, blurred.rgb, alpha), sharp.a);
}
