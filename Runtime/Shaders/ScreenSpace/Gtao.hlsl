// GTAO（Ground Truth Ambient Occlusion）を半解像度で求める。出力は可視の割合（1 が遮蔽なし）。
// 中心と周りの位置は、深度のピラミッドの 1 段目（2x2 の最も近い深度）から作る。法線は GBuffer2 から読む。
// トゥーンの画素（ステンシルの印）は GBuffer を持たないので、法線を深度から作る。受け取らない設定なら 1 を書く。
// 方向（スライス）ごとに、両側の地平線の角度を探し、余弦で重みを付けた可視の割合を解析的に積分する
// （Jimenez ほか 2016「Practical Realtime Strategies for Accurate Indirect Occlusion」、XeGTAO と同じ式）。
// スライスの合計は、遮るものが無いときの合計で割る（開けた面が、スライスの向きのノイズで暗くならないように）。
//
// ルート定数: 0 リングの番号  1 フレームの定数のオフセット  2 深度のピラミッドの 1 段目の SRV  3 GBuffer2 の SRV
//             4 ステンシルの SRV（フル解像度）  5 半径（m）  6 強さ  7 掛ける最大の距離（m）
//             8 トゥーンに掛けるか（0 か 1）  9-10 半解像度の幅と高さ  11 出力（RWTexture2D<float>）の UAV
// async compute のキューで動かすので、Compute シェーダにする（FR-RG-08）。
#include "../GBufferEncoding.hlsli"

cbuffer GtaoConstants : register(b0)
{
    uint frame_ring_index;
    uint frame_ring_offset;
    uint half_depth_index;
    uint gbuffer2_index;
    uint stencil_index;
    float radius;
    float intensity;
    float falloff_distance;
    uint toon_receive;
    uint half_width;
    uint half_height;
    uint output_index;
};

static const uint FRAME_VIEW_PROJ = 0;
static const uint FRAME_INVERSE_VIEW_PROJ = 128;
static const uint FRAME_CAMERA = 192;
static const uint FRAME_SCREEN = 240;
static const float GTAO_PI = 3.14159265;
static const float GTAO_HALF_PI = 1.57079633;
// shortcut: スライスと段の数は固定で、ぼかしもしない（ノイズは TAA が均す）。品質の段を持つときに Volume へ出す。
static const uint SLICE_COUNT = 2;
static const uint STEP_COUNT = 6;
// 画面の上の半径の上限（半解像度の画素）。近くの物体で探す範囲が広がりすぎないようにする。
static const float MAX_RADIUS_PIXELS = 64.0;

float4x4 LoadFrameMatrix(ByteAddressBuffer ring, uint offset)
{
    return float4x4(asfloat(ring.Load4(offset)), asfloat(ring.Load4(offset + 16)), asfloat(ring.Load4(offset + 32)),
                    asfloat(ring.Load4(offset + 48)));
}

// 半解像度の画素 p の中心（フル解像度の 2x2 の中心）と深度から、世界座標を求める（Reverse-Z）。
float3 ReconstructWorld(float4x4 inverse_view_projection, float4 screen, float2 half_pixel, float depth)
{
    const float2 full_pixel = half_pixel * 2.0;
    const float2 ndc = float2(full_pixel.x * screen.z * 2.0 - 1.0, 1.0 - full_pixel.y * screen.w * 2.0);
    const float4 world = mul(float4(ndc, depth, 1.0), inverse_view_projection);
    return world.xyz / world.w;
}

float LoadHalfDepth(Texture2D<float4> depth_texture, int2 p)
{
    return depth_texture.Load(int3(clamp(p, int2(0, 0), int2(half_width - 1, half_height - 1)), 0)).r;
}

float InterleavedGradientNoise(float2 position)
{
    return frac(52.9829189 * frac(dot(position, float2(0.06711056, 0.00583715))));
}

// 半解像度の画素 p の可視の割合。
float ComputeGtao(int2 p)
{
    Texture2D<float4> depth_texture = ResourceDescriptorHeap[half_depth_index];
    const float depth = LoadHalfDepth(depth_texture, p);
    if (depth <= 0.0)
    {
        return 1.0;
    }
    Texture2D<uint2> stencil_texture = ResourceDescriptorHeap[stencil_index];
    const bool toon = stencil_texture.Load(int3(p * 2, 0)).y != 0;
    if (toon && toon_receive == 0)
    {
        return 1.0;
    }

    ByteAddressBuffer ring = ResourceDescriptorHeap[frame_ring_index];
    const float4x4 view_projection = LoadFrameMatrix(ring, frame_ring_offset + FRAME_VIEW_PROJ);
    const float4x4 inverse_view_projection = LoadFrameMatrix(ring, frame_ring_offset + FRAME_INVERSE_VIEW_PROJ);
    const float3 camera_position = asfloat(ring.Load3(frame_ring_offset + FRAME_CAMERA));
    const float4 screen = asfloat(ring.Load4(frame_ring_offset + FRAME_SCREEN));

    const float2 center = float2(p) + 0.5;
    const float3 world_position = ReconstructWorld(inverse_view_projection, screen, center, depth);
    const float camera_distance = length(camera_position - world_position);
    if (camera_distance >= falloff_distance)
    {
        return 1.0;
    }
    const float3 view = (camera_position - world_position) / max(camera_distance, 1e-6);

    float3 normal;
    if (toon)
    {
        // 左右と上下のうち、深度の差の小さい側で接線を作る（物体の縁で、奥の面を拾わないように）。
        const float depth_left = LoadHalfDepth(depth_texture, p + int2(-1, 0));
        const float depth_right = LoadHalfDepth(depth_texture, p + int2(1, 0));
        const float depth_up = LoadHalfDepth(depth_texture, p + int2(0, -1));
        const float depth_down = LoadHalfDepth(depth_texture, p + int2(0, 1));
        const float3 tangent_x =
            abs(depth_right - depth) < abs(depth_left - depth)
                ? ReconstructWorld(inverse_view_projection, screen, center + float2(1, 0), depth_right) - world_position
                : world_position - ReconstructWorld(inverse_view_projection, screen, center - float2(1, 0), depth_left);
        const float3 tangent_y =
            abs(depth_down - depth) < abs(depth_up - depth)
                ? ReconstructWorld(inverse_view_projection, screen, center + float2(0, 1), depth_down) - world_position
                : world_position - ReconstructWorld(inverse_view_projection, screen, center - float2(0, 1), depth_up);
        normal = normalize(cross(tangent_y, tangent_x));
        normal = dot(normal, view) < 0.0 ? -normal : normal;
    }
    else
    {
        Texture2D<float4> gbuffer2 = ResourceDescriptorHeap[gbuffer2_index];
        normal = DecodeNormalOct24(gbuffer2.Load(int3(p * 2, 0)).rgb);
    }

    // 世界の半径を、画面の上の長さ（半解像度の画素）にする。
    const float3 side = normalize(cross(view, abs(view.y) < 0.99 ? float3(0, 1, 0) : float3(1, 0, 0)));
    const float4 clip_center = mul(float4(world_position, 1.0), view_projection);
    const float4 clip_edge = mul(float4(world_position + side * radius, 1.0), view_projection);
    const float2 offset_ndc = clip_edge.xy / clip_edge.w - clip_center.xy / clip_center.w;
    const float radius_pixels = min(length(offset_ndc * float2(half_width, half_height) * 0.5), MAX_RADIUS_PIXELS);
    if (radius_pixels < 1.0)
    {
        return 1.0;
    }
    const float step_pixels = radius_pixels / STEP_COUNT;

    const float noise = InterleavedGradientNoise(float2(p) + 0.5);
    float visibility = 0.0;
    // 遮るものが無いときのスライスの値の合計。スライスの値は向きで変わり（1 になるのは、全方向の平均）、
    // 少ないスライスの合計は 1 からずれる。この合計で割って、開けた面をちょうど 1 にする。
    float unoccluded = 0.0;
    [loop] for (uint slice = 0; slice < SLICE_COUNT; ++slice)
    {
        const float angle = (slice + noise) * GTAO_PI / SLICE_COUNT;
        const float2 direction = float2(cos(angle), sin(angle)); // 画面の画素の向き（y は下）

        // スライスの面: 画面の向きに対応する世界の向きを、視線に直交させる。
        const float3 along = ReconstructWorld(inverse_view_projection, screen, center + direction * 4.0, depth) -
                             world_position;
        const float3 ortho_direction = normalize(along - view * dot(along, view));
        const float3 axis = normalize(cross(ortho_direction, view));
        const float3 projected_normal = normal - axis * dot(normal, axis);
        const float projected_length = max(length(projected_normal), 1e-4);
        const float cos_normal = saturate(dot(projected_normal, view) / projected_length);
        const float normal_angle = sign(dot(ortho_direction, projected_normal)) * acos(cos_normal);

        // 両側の地平線の余弦（-1 が遮るものなし）。半径より遠いサンプルは、遮るものなしへ寄せる。
        float horizon_cos_positive = -1.0;
        float horizon_cos_negative = -1.0;
        [loop] for (uint step = 0; step < STEP_COUNT; ++step)
        {
            const float distance_pixels = max(1.0, (step + frac(noise + step * 0.618034)) * step_pixels);
            [unroll] for (uint s = 0; s < 2; ++s)
            {
                const float sign_side = s == 0 ? 1.0 : -1.0;
                const int2 sample_pixel = int2(floor(center + direction * distance_pixels * sign_side));
                const float sample_depth = LoadHalfDepth(depth_texture, sample_pixel);
                if (sample_depth <= 0.0)
                {
                    continue;
                }
                const float3 delta =
                    ReconstructWorld(inverse_view_projection, screen, float2(sample_pixel) + 0.5, sample_depth) -
                    world_position;
                const float sample_distance = length(delta);
                if (sample_distance < 1e-5)
                {
                    continue;
                }
                const float weight = saturate((radius - sample_distance) / (radius * 0.4));
                const float horizon_cos = lerp(-1.0, dot(delta / sample_distance, view), weight);
                if (s == 0)
                {
                    horizon_cos_positive = max(horizon_cos_positive, horizon_cos);
                }
                else
                {
                    horizon_cos_negative = max(horizon_cos_negative, horizon_cos);
                }
            }
        }

        float h0 = -acos(horizon_cos_negative);
        float h1 = acos(horizon_cos_positive);
        h0 = normal_angle + max(h0 - normal_angle, -GTAO_HALF_PI);
        h1 = normal_angle + min(h1 - normal_angle, GTAO_HALF_PI);
        const float sin_normal = sin(normal_angle);
        const float arc0 = (cos_normal + 2.0 * h0 * sin_normal - cos(2.0 * h0 - normal_angle)) * 0.25;
        const float arc1 = (cos_normal + 2.0 * h1 * sin_normal - cos(2.0 * h1 - normal_angle)) * 0.25;
        visibility += projected_length * (arc0 + arc1);
        unoccluded += projected_length * (cos_normal + normal_angle * sin_normal);
    }
    visibility = saturate(visibility / max(unoccluded, 1e-4));

    // 強さは指数にする（既定の 0.4 で指数 1、つまり GTAO の値そのもの）。
    const float ao = pow(max(visibility, 1e-4), intensity * 2.5);
    // 掛ける最大の距離の手前 10% で、1 へ戻す。
    const float fade = saturate((falloff_distance - camera_distance) / (falloff_distance * 0.1));
    return lerp(1.0, ao, fade);
}

[numthreads(8, 8, 1)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= half_width || id.y >= half_height)
    {
        return;
    }
    RWTexture2D<float> output = ResourceDescriptorHeap[output_index];
    output[id.xy] = ComputeGtao(int2(id.xy));
}
