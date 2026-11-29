// 画面空間の反射（SSR）。深度のピラミッド（HZB。Reverse-Z なので 2x2 の最も近い深度）をたどってレイの当たりを探し、
// 当たった点を前のフレームの行列で再投影して、前のフレームの色（TAA の履歴）を拾う。
// 出力は RGB が反射の色（今のフレームの露出に合わせたプリエクスポージャ済み）、A が確からしさ（0 なら反射なし）。
// レイは画面の画素の座標と NDC の深度で表す（透視でも NDC の深度は画面の上で線形なので、直線のまま進める）。
// トゥーンの画素（ステンシルの印）は GBuffer を持たないので、法線を深度から作り、滑らかさは toon_smoothness にする。
//
// ルート定数: 0 リングの番号  1 フレームの定数のオフセット  2 GBuffer2 の SRV  3 ステンシルの SRV  4 履歴の SRV
//             5 トゥーンに掛けるか（0 か 1）  6-7 幅と高さ  8 ピラミッドの段の数（5 まで）  9-13 段ごとの SRV
//             14 最大のステップ数  15 物体の厚み  16 最小の滑らかさ  17 滑らかさのフェードの始まり
//             18 画面の端のフェードの幅（UV）  19 トゥーンの滑らかさ
#include "../Exposure.hlsli"
#include "../GBufferEncoding.hlsli"

cbuffer SsrConstants : register(b0)
{
    uint frame_ring_index;
    uint frame_ring_offset;
    uint gbuffer2_index;
    uint stencil_index;
    uint history_index;
    uint toon_receive;
    uint width;
    uint height;
    uint level_count;
    uint level_index0;
    uint level_index1;
    uint level_index2;
    uint level_index3;
    uint level_index4;
    float max_ray_steps;
    float object_thickness;
    float minimum_smoothness;
    float smoothness_fade_start;
    float screen_edge_fade_distance;
    float toon_smoothness;
};

static const uint FRAME_VIEW_PROJ = 0;
static const uint FRAME_PREVIOUS_VIEW_PROJ = 64;
static const uint FRAME_INVERSE_VIEW_PROJ = 128;
static const uint FRAME_CAMERA = 192;
static const uint FRAME_EXPOSURE = 236;
static const float SSR_INFINITY = 1e30;

float4 VSMain(uint id : SV_VertexID) : SV_Position
{
    const float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

float4x4 LoadFrameMatrix(ByteAddressBuffer ring, uint offset)
{
    return float4x4(asfloat(ring.Load4(offset)), asfloat(ring.Load4(offset + 16)), asfloat(ring.Load4(offset + 32)),
                    asfloat(ring.Load4(offset + 48)));
}

uint GetLevelIndex(uint level)
{
    switch (level)
    {
    case 0:
        return level_index0;
    case 1:
        return level_index1;
    case 2:
        return level_index2;
    case 3:
        return level_index3;
    default:
        return level_index4;
    }
}

// 段 level の画素 cell の深度。段 level の 1 画素は、フル解像度の 2^level 四方を覆う。
float LoadLevelDepth(uint level, int2 cell)
{
    Texture2D<float4> level_texture = ResourceDescriptorHeap[NonUniformResourceIndex(GetLevelIndex(level))];
    const int2 size = int2(max((width + (1u << level) - 1u) >> level, 1u),
                           max((height + (1u << level) - 1u) >> level, 1u));
    return level_texture.Load(int3(clamp(cell, int2(0, 0), size - 1), 0)).r;
}

// フル解像度の画素の座標（中心は +0.5）と NDC の深度から、世界座標を求める。
float3 ReconstructWorld(float4x4 inverse_view_projection, float2 pixel, float depth)
{
    const float2 ndc = float2(pixel.x / width * 2.0 - 1.0, 1.0 - pixel.y / height * 2.0);
    const float4 world = mul(float4(ndc, depth, 1.0), inverse_view_projection);
    return world.xyz / world.w;
}

// 深度から法線を作る（トゥーン用）。左右と上下のうち、深度の差の小さい側で接線を作る。
float3 NormalFromDepth(float4x4 inverse_view_projection, int2 p, float depth, float3 world_position,
                       float3 view)
{
    const float depth_left = LoadLevelDepth(0, p + int2(-1, 0));
    const float depth_right = LoadLevelDepth(0, p + int2(1, 0));
    const float depth_up = LoadLevelDepth(0, p + int2(0, -1));
    const float depth_down = LoadLevelDepth(0, p + int2(0, 1));
    const float2 center = float2(p) + 0.5;
    const float3 tangent_x =
        abs(depth_right - depth) < abs(depth_left - depth)
            ? ReconstructWorld(inverse_view_projection, center + float2(1, 0), depth_right) - world_position
            : world_position - ReconstructWorld(inverse_view_projection, center - float2(1, 0), depth_left);
    const float3 tangent_y =
        abs(depth_down - depth) < abs(depth_up - depth)
            ? ReconstructWorld(inverse_view_projection, center + float2(0, 1), depth_down) - world_position
            : world_position - ReconstructWorld(inverse_view_projection, center - float2(0, 1), depth_up);
    float3 normal = normalize(cross(tangent_y, tangent_x));
    return dot(normal, view) < 0.0 ? -normal : normal;
}

float4 PSMain(float4 position : SV_Position) : SV_Target
{
    const int2 p = int2(position.xy);
    const float depth = LoadLevelDepth(0, p);
    if (depth <= 0.0)
    {
        return 0.0;
    }
    Texture2D<uint2> stencil_texture = ResourceDescriptorHeap[stencil_index];
    const bool toon = stencil_texture.Load(int3(p, 0)).y != 0;
    if (toon && toon_receive == 0)
    {
        return 0.0;
    }

    ByteAddressBuffer ring = ResourceDescriptorHeap[frame_ring_index];
    const float4x4 view_projection = LoadFrameMatrix(ring, frame_ring_offset + FRAME_VIEW_PROJ);
    const float4x4 previous_view_projection = LoadFrameMatrix(ring, frame_ring_offset + FRAME_PREVIOUS_VIEW_PROJ);
    const float4x4 inverse_view_projection = LoadFrameMatrix(ring, frame_ring_offset + FRAME_INVERSE_VIEW_PROJ);
    const float3 camera_position = asfloat(ring.Load3(frame_ring_offset + FRAME_CAMERA));

    const float2 center = float2(p) + 0.5;
    const float3 world_position = ReconstructWorld(inverse_view_projection, center, depth);
    const float camera_distance = length(camera_position - world_position);
    const float3 view = (camera_position - world_position) / max(camera_distance, 1e-6);

    float3 normal;
    float smoothness;
    if (toon)
    {
        normal = NormalFromDepth(inverse_view_projection, p, depth, world_position, view);
        smoothness = toon_smoothness;
    }
    else
    {
        Texture2D<float4> gbuffer2 = ResourceDescriptorHeap[gbuffer2_index];
        const float4 g2 = gbuffer2.Load(int3(p, 0));
        normal = DecodeNormalOct24(g2.rgb);
        smoothness = g2.a;
    }
    if (smoothness < minimum_smoothness)
    {
        return 0.0;
    }
    const float smoothness_fade =
        saturate((smoothness - minimum_smoothness) / max(smoothness_fade_start - minimum_smoothness, 1e-4));
    const float3 reflection = reflect(-view, normal);

    // レイの終わりを、カメラの手前へ出ないところまで伸ばす（クリップの w が正のまま）。
    const float4 clip_start = mul(float4(world_position, 1.0), view_projection);
    const float4 clip_direction = mul(float4(reflection, 0.0), view_projection);
    float ray_length = camera_distance * 4.0 + 1.0;
    if (clip_direction.w < 0.0)
    {
        ray_length = min(ray_length, 0.9 * clip_start.w / -clip_direction.w);
    }
    const float4 clip_end = clip_start + clip_direction * ray_length;
    const float3 ndc_end = clip_end.xyz / clip_end.w;
    const float3 origin = float3(center, depth);
    const float3 end = float3((ndc_end.x * 0.5 + 0.5) * width, (0.5 - ndc_end.y * 0.5) * height, ndc_end.z);
    const float3 direction = end - origin;
    const float pixel_length = max(abs(direction.x), abs(direction.y));
    if (pixel_length < 1.0)
    {
        return 0.0;
    }

    // 画面と深度の範囲（0〜1）を出るところまでを、レイの範囲にする。
    float t_max = 1.0;
    t_max = min(t_max, direction.x > 0.0 ? (width - origin.x) / direction.x
                                         : (direction.x < 0.0 ? -origin.x / direction.x : SSR_INFINITY));
    t_max = min(t_max, direction.y > 0.0 ? (height - origin.y) / direction.y
                                         : (direction.y < 0.0 ? -origin.y / direction.y : SSR_INFINITY));
    t_max = min(t_max, direction.z < 0.0 ? -origin.z / direction.z
                                         : (direction.z > 0.0 ? (1.0 - origin.z) / direction.z : SSR_INFINITY));

    // HZB をたどる。前にある（レイの深度が段の最も近い深度より大きい）あいだは段を上げて大きく進み、
    // 当たりそうなら段を下げる。0 段で当たったら終わる。自分に当たらないように、1.5 画素先から始める。
    const float t_epsilon = 0.01 / pixel_length;
    float t = 1.5 / pixel_length;
    int level = 0;
    const int max_level = int(level_count) - 1;
    const uint step_count = uint(round(max_ray_steps));
    bool hit = false;
    for (uint i = 0; i < step_count && t < t_max; ++i)
    {
        const float3 ray = origin + direction * t;
        const float cell_size = float(1u << uint(level));
        const float2 cell = floor(ray.xy / cell_size);
        const float surface = LoadLevelDepth(uint(level), int2(cell));
        const float2 boundary = (cell + float2(direction.x > 0.0 ? 1.0 : 0.0, direction.y > 0.0 ? 1.0 : 0.0)) *
                                cell_size;
        const float t_x = direction.x != 0.0 ? (boundary.x - origin.x) / direction.x : SSR_INFINITY;
        const float t_y = direction.y != 0.0 ? (boundary.y - origin.y) / direction.y : SSR_INFINITY;
        const float t_cell = min(t_x, t_y) + t_epsilon;
        if (ray.z > surface)
        {
            const float t_surface = direction.z < 0.0 ? (surface - origin.z) / direction.z : SSR_INFINITY;
            if (t_surface < t_cell)
            {
                // この画素の中で、最も近い深度の面まで降りる。細かい段で確かめる。
                t = max(t, t_surface);
                if (level == 0)
                {
                    hit = true;
                    break;
                }
                --level;
            }
            else
            {
                t = t_cell;
                level = min(level + 1, max_level);
            }
        }
        else if (level == 0)
        {
            hit = true;
            break;
        }
        else
        {
            --level;
        }
    }
    if (!hit || t >= t_max)
    {
        return 0.0;
    }

    // 面の後ろへ厚みより深く入ったレイは、裏を通ったとみなして捨てる。
    const float3 hit_ray = origin + direction * t;
    const int2 hit_pixel = int2(hit_ray.xy);
    const float hit_depth = LoadLevelDepth(0, hit_pixel);
    if (hit_depth <= 0.0)
    {
        return 0.0;
    }
    const float3 hit_world = ReconstructWorld(inverse_view_projection, float2(hit_pixel) + 0.5, hit_depth);
    const float surface_distance = length(hit_world - camera_position);
    const float ray_distance = length(ReconstructWorld(inverse_view_projection, hit_ray.xy, hit_ray.z) - camera_position);
    if (ray_distance - surface_distance > object_thickness * max(surface_distance, 1.0))
    {
        return 0.0;
    }

    // 当たった点を前のフレームへ再投影する。
    const float4 previous_clip = mul(float4(hit_world, 1.0), previous_view_projection);
    if (previous_clip.w <= 0.0)
    {
        return 0.0;
    }
    const float2 previous_ndc = previous_clip.xy / previous_clip.w;
    const float2 previous_uv = float2(previous_ndc.x * 0.5 + 0.5, 0.5 - previous_ndc.y * 0.5);
    if (any(previous_uv < 0.0) || any(previous_uv >= 1.0))
    {
        return 0.0;
    }
    Texture2D<float4> history = ResourceDescriptorHeap[history_index];
    uint history_width;
    uint history_height;
    history.GetDimensions(history_width, history_height);
    const float4 history_color = history.Load(int3(previous_uv * float2(history_width, history_height), 0));
    // 履歴は書いたフレームの露出の係数（アルファ）が掛かっているので、今の露出に合わせる。
    const float exposure = GetPreExposure(ring.Load(frame_ring_offset + FRAME_EXPOSURE));
    const float3 color = history_color.rgb * (history_color.a > 0.0 ? exposure / history_color.a : 1.0);

    const float2 hit_uv = hit_ray.xy / float2(width, height);
    const float edge = min(min(hit_uv.x, 1.0 - hit_uv.x), min(hit_uv.y, 1.0 - hit_uv.y));
    const float edge_fade = saturate(edge / max(screen_edge_fade_distance, 1e-4));
    return float4(color, smoothness_fade * edge_fade);
}
