// TAA。現在の Scene Color と、再投影した前のフレームの出力（履歴）を混ぜる。
// 手順は Playdead の temporal（commit 4795aa0、MIT License）の TemporalReprojection.shader から組み立てた:
// 3x3 で最も手前の画素の MV で履歴の位置を求め、YCoCg で現在の 3x3 の箱にクリップしてから混ぜる。
// 出力のアルファには、このフレームの照明が掛けた露出の係数を入れる（次のフレームが履歴の色を合わせる）。

#include "../Exposure.hlsli"
#include "../TemporalAA.hlsli"

cbuffer TemporalAAConstants : register(b0)
{
    uint color_index;
    uint history_index;
    uint motion_index;
    uint depth_index;
    uint exposure_index;
    uint width;
    uint height;
    uint history_valid;    // 0 なら現在の色をそのまま書く
    float frame_influence; // 現在のフレームを混ぜる割合
};

float4 VSMain(uint id : SV_VertexID, out float2 uv : TEXCOORD0) : SV_Position
{
    uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

// 3x3 で最も手前（Reverse-Z なので深度が最大）の画素。物の縁の画素が、手前の物の動きで履歴を引くようにする。
// 同じ深度なら中心を選ぶ（平らな所では、その画素の MV を使う）。
int2 FindClosestPixel3x3(Texture2D<float> depth_texture, int2 pixel, int2 last)
{
    int2 closest = pixel;
    float closest_depth = depth_texture.Load(int3(pixel, 0));
    for (int y = -1; y <= 1; ++y)
    {
        for (int x = -1; x <= 1; ++x)
        {
            const int2 neighbor = clamp(pixel + int2(x, y), int2(0, 0), last);
            const float depth = depth_texture.Load(int3(neighbor, 0));
            if (depth > closest_depth)
            {
                closest_depth = depth;
                closest = neighbor;
            }
        }
    }
    return closest;
}

// 現在の色の 3x3 の最小と最大（YCoCg）。履歴がこの箱の外なら、今は見えていない色とみなす。
void ComputeNeighborhoodBox3x3(Texture2D<float4> color_texture, int2 pixel, int2 last, out float3 box_min,
                               out float3 box_max)
{
    box_min = RgbToYCoCg(color_texture.Load(int3(pixel, 0)).rgb);
    box_max = box_min;
    for (int y = -1; y <= 1; ++y)
    {
        for (int x = -1; x <= 1; ++x)
        {
            const int2 neighbor = clamp(pixel + int2(x, y), int2(0, 0), last);
            const float3 neighbor_color = RgbToYCoCg(color_texture.Load(int3(neighbor, 0)).rgb);
            box_min = min(box_min, neighbor_color);
            box_max = max(box_max, neighbor_color);
        }
    }
}

float4 PSMain(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D<float4> color_texture = ResourceDescriptorHeap[color_index];
    ByteAddressBuffer exposure = ResourceDescriptorHeap[exposure_index];
    const int2 pixel = int2(position.xy);
    const int2 last = int2(width, height) - 1;
    const float3 current = color_texture.Load(int3(pixel, 0)).rgb;
    const float used_exposure = asfloat(exposure.Load(EXPOSURE_OFFSET_USED));
    if (history_valid == 0)
    {
        return float4(current, used_exposure);
    }

    Texture2D<float> depth_texture = ResourceDescriptorHeap[depth_index];
    Texture2D<float2> motion_texture = ResourceDescriptorHeap[motion_index];
    const int2 closest = FindClosestPixel3x3(depth_texture, pixel, last);
    const float2 history_uv = ComputeHistoryUv(uv, motion_texture.Load(int3(closest, 0)));
    if (any(history_uv < 0.0) || any(history_uv > 1.0))
    {
        return float4(current, used_exposure); // 前のフレームでは画面の外
    }

    Texture2D<float4> history_texture = ResourceDescriptorHeap[history_index];
    const float4 history = SampleHistoryBicubic(history_texture, history_uv, float2(width, height));
    // 履歴は書いたフレームの露出でプリエクスポージャ済みなので、今 / 前 の比を掛けて合わせる。
    const float exposure_ratio = history.a > 0.0 ? used_exposure / history.a : 1.0;

    float3 box_min;
    float3 box_max;
    ComputeNeighborhoodBox3x3(color_texture, pixel, last, box_min, box_max);
    const float3 clipped = ClipHistoryYCoCg(RgbToYCoCg(history.rgb * exposure_ratio), box_min, box_max);
    const float3 blended = YCoCgToRgb(lerp(clipped, RgbToYCoCg(current), frame_influence));
    return float4(max(blended, 0.0), used_exposure);
}
