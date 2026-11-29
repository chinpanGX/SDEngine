// TAAU（Temporal Anti-Aliasing Upscale）。内部解像度の Scene Color を、出力の大きさの履歴に混ぜて
// 出力の大きさにする。手順は PostProcess/TemporalAA.hlsl と同じ（3x3 で最も手前の深度の MV で履歴の位置を求め、
// 履歴を双三次で引き、YCoCg で現在の 3x3 の箱にクリップしてから混ぜる）。違いは、現在の色と深度と MV を、
// 出力の画素に対応する内部解像度の画素から読むこと。毎フレームのジッタで内部解像度の画素の中の位置が変わるので、
// 履歴に積むと出力の細かさに近づく。
// 出力のアルファには、このフレームの照明が掛けた露出の係数を入れる（次のフレームが履歴の色を合わせる）。

#include "../Exposure.hlsli"
#include "../TemporalAA.hlsli"

cbuffer TaauConstants : register(b0)
{
    uint color_index;
    uint history_index;
    uint motion_index;
    uint depth_index;
    uint exposure_index;
    uint width;            // 出力の大きさ
    uint height;
    uint history_valid;    // 0 なら現在の色をそのまま書く
    float frame_influence; // 現在のフレームを混ぜる割合
    uint input_width;      // 内部解像度
    uint input_height;
};

float4 VSMain(uint id : SV_VertexID, out float2 uv : TEXCOORD0) : SV_Position
{
    uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

float4 PSMain(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D<float4> color_texture = ResourceDescriptorHeap[color_index];
    ByteAddressBuffer exposure = ResourceDescriptorHeap[exposure_index];
    int2 last = int2(input_width, input_height) - 1;
    // 出力の画素の中心を含む内部解像度の画素（最近傍）。
    // shortcut: ジッタの位置で重みを付けず最近傍で読む。にじみが目立てば、ジッタの位置からの距離で重みを付ける。
    int2 pixel = clamp(int2(uv * float2(input_width, input_height)), int2(0, 0), last);
    float3 color = color_texture.Load(int3(pixel, 0)).rgb;
    float used_exposure = asfloat(exposure.Load(EXPOSURE_OFFSET_USED));
    if (history_valid == 0)
    {
        return float4(color, used_exposure);
    }

    // 3x3 の現在の色の箱（YCoCg）と、最も手前の深度（Reverse-Z なので最大）の画素。どちらも内部解像度。
    Texture2D<float> depth_texture = ResourceDescriptorHeap[depth_index];
    float3 center = RgbToYCoCg(color);
    float3 box_min = center;
    float3 box_max = center;
    int2 closest = pixel;
    float closest_depth = depth_texture.Load(int3(pixel, 0));
    for (int y = -1; y <= 1; ++y)
    {
        for (int x = -1; x <= 1; ++x)
        {
            int2 neighbor = clamp(pixel + int2(x, y), int2(0, 0), last);
            float3 sample_color = RgbToYCoCg(color_texture.Load(int3(neighbor, 0)).rgb);
            box_min = min(box_min, sample_color);
            box_max = max(box_max, sample_color);
            float sample_depth = depth_texture.Load(int3(neighbor, 0));
            if (sample_depth > closest_depth)
            {
                closest_depth = sample_depth;
                closest = neighbor;
            }
        }
    }

    // MV は UV の単位なので、出力の UV にそのまま使える。
    Texture2D<float2> motion_texture = ResourceDescriptorHeap[motion_index];
    float2 history_uv = ComputeHistoryUv(uv, motion_texture.Load(int3(closest, 0)));
    if (any(history_uv < 0.0) || any(history_uv > 1.0))
    {
        return float4(color, used_exposure); // 前のフレームでは画面の外
    }

    Texture2D<float4> history_texture = ResourceDescriptorHeap[history_index];
    float4 history = SampleHistoryBicubic(history_texture, history_uv, float2(width, height));
    // 履歴は書いたフレームの露出でプリエクスポージャ済みなので、今 / 前 の比を掛けて合わせる。
    float exposure_ratio = history.a > 0.0 ? used_exposure / history.a : 1.0;
    float3 clipped = ClipHistoryYCoCg(RgbToYCoCg(history.rgb * exposure_ratio), box_min, box_max);
    float3 blended = YCoCgToRgb(lerp(clipped, center, frame_influence));
    return float4(max(blended, 0.0), used_exposure);
}
