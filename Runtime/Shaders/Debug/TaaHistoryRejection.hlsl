// TAA の履歴の棄却の確認表示。TemporalAA.hlsl と同じ箱とクリップを計算し直し、履歴がクリップで動いた割合を
// 黒、赤、黄、白の順のヒートマップで出す。前のフレームで画面の外だった画素は白（全部棄却）。履歴が無いときは黒。
//
// ルート定数: 0 Scene Color  1 履歴  2 Motion Vectors  3 深度  4 露出のバッファ  5 幅  6 高さ  7 履歴が有効か
//   8 sRGB に符号化するか
#include "../Exposure.hlsli"
#include "../TemporalAA.hlsli"

cbuffer TaaRejectionConstants : register(b0)
{
    uint color_index;
    uint history_index;
    uint motion_index;
    uint depth_index;
    uint exposure_index;
    uint width;
    uint height;
    uint history_valid;
    uint encode_srgb;
};

float4 VSMain(uint id : SV_VertexID, out float2 uv : TEXCOORD0) : SV_Position
{
    uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

float3 LinearToSrgb(float3 c)
{
    return lerp(1.055f * pow(max(c, 0.0f), 1.0f / 2.4f) - 0.055f, c * 12.92f, step(c, 0.0031308f));
}

// 履歴をクリップで動かした割合（0 はそのまま使う、1 は全部棄却）。
float ComputeRejection(int2 pixel)
{
    Texture2D<float4> color_texture = ResourceDescriptorHeap[color_index];
    Texture2D<float> depth_texture = ResourceDescriptorHeap[depth_index];
    Texture2D<float2> motion_texture = ResourceDescriptorHeap[motion_index];
    Texture2D<float4> history_texture = ResourceDescriptorHeap[history_index];
    ByteAddressBuffer exposure = ResourceDescriptorHeap[exposure_index];
    int2 last = int2(width, height) - 1;

    float3 center = RgbToYCoCg(color_texture.Load(int3(pixel, 0)).rgb);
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

    // TAA のピクセルシェーダの uv（画素の中心）と同じ値。
    float2 uv = (float2(pixel) + 0.5f) / float2(width, height);
    float2 history_uv = ComputeHistoryUv(uv, motion_texture.Load(int3(closest, 0)));
    if (any(history_uv < 0.0) || any(history_uv > 1.0))
    {
        return 1.0f;
    }
    float4 history = SampleHistoryBicubic(history_texture, history_uv, float2(width, height));
    float used_exposure = asfloat(exposure.Load(EXPOSURE_OFFSET_USED));
    float exposure_ratio = history.a > 0.0 ? used_exposure / history.a : 1.0;
    float3 unclipped = RgbToYCoCg(history.rgb * exposure_ratio);
    float3 clipped = ClipHistoryYCoCg(unclipped, box_min, box_max);
    return saturate(length(clipped - unclipped) / max(length(unclipped), 1e-4f));
}

float4 PSMain(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    float3 color = float3(0.0f, 0.0f, 0.0f);
    if (history_valid != 0)
    {
        int2 size = int2(width, height);
        int2 pixel = clamp(int2(uv * float2(size)), int2(0, 0), size - 1);
        float t = ComputeRejection(pixel);
        color = float3(saturate(3.0f * t), saturate(3.0f * t - 1.0f), saturate(3.0f * t - 2.0f));
    }
    if (encode_srgb != 0)
    {
        color = LinearToSrgb(color);
    }
    return float4(color, 1.0f);
}
