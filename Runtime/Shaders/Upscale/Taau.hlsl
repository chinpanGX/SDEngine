// TAAU（Temporal Anti-Aliasing Upscale）。内部解像度の Scene Color を、出力の大きさの履歴に混ぜて
// 出力の大きさにする。手順は PostProcess/TemporalAA.hlsl と同じ（3x3 で最も手前の深度の MV で履歴の位置を求め、
// 履歴を双三次で引き、YCoCg で現在の 3x3 の箱にクリップしてから混ぜる）。違いは次の 3 つ。
// - 現在の色と深度と MV を、出力の画素に対応する内部解像度の画素から読む。描いた点はジッタだけずれているので、
//   読む位置にもジッタを足す。
// - 内部解像度の画素の中心（サンプルの位置）が出力の画素の中に落ちたフレームだけ、現在の色を混ぜる。外に落ちた
//   サンプルを混ぜると、内部解像度の画素の大きさでぼけるため。
// - 履歴に積んだ数が少ないうちは、混ぜる割合を単純な平均にする。出力の 1 画素にサンプルが落ちるのは、面積の比の
//   フレームに 1 回なので、固定の割合だと最初のサンプルが長く残る。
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
    uint history_frames;   // 履歴に積んだフレームの数。0 なら履歴なし（現在の色をそのまま書く）
    float frame_influence; // 現在のフレームを混ぜる割合
    uint input_width;      // 内部解像度
    uint input_height;
    // 射影に掛けたジッタ（内部解像度の画素の単位）。float2 にすると 16 バイトの境界で次の行へ送られ、CPU の
    // 詰め方とずれるので、スカラーで持つ。
    float jitter_x;
    float jitter_y;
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
    float2 input_size = float2(input_width, input_height);
    float2 output_size = float2(width, height);
    // 出力の画素の中心が写っている内部解像度の位置。描いた点は jitter だけずれているので、足す。
    float2 input_position = uv * input_size + float2(jitter_x, jitter_y);
    int2 pixel = clamp(int2(floor(input_position)), int2(0, 0), last);
    // サンプルの位置（内部解像度の画素の中心）の、出力の画素の中心からのずれ（出力の画素の単位）。
    // 重みは出力の画素の中か外かの 2 値にする。外のサンプルを少しでも混ぜると、細い線がぼけるため。
    // 既知の限界: ジッタを止めたデバッグの表示では、内部解像度が 0.5 倍のとき、どのサンプルも出力の画素の境界に落ちて
    // 重みが 0 になり、履歴だけが残る。ジッタを止めたままアップスケールの絵を調べる必要が出たら、ジッタが 0 の
    // ときだけ最も近いサンプルを混ぜる。
    float2 offset = (float2(pixel) + 0.5 - input_position) * output_size / input_size;
    float sample_weight = all(abs(offset) < 0.5) ? 1.0 : 0.0;
    float3 color = color_texture.Load(int3(pixel, 0)).rgb;
    float used_exposure = asfloat(exposure.Load(EXPOSURE_OFFSET_USED));
    if (history_frames == 0)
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
    // 出力の 1 画素にサンプルが落ちるのは area_ratio フレームに 1 回。積んだ数が少ないうちは、落ちたサンプルの
    // 単純な平均にする。
    // 既知の限界: 積んだ数はビューごとに 1 つで、画面の外から入った画素だけを数え直すことはしない。その画素は
    // 固定の割合で収束するので、遅い。画面の端の収束の遅さが絵で目立ったら、画素ごとの数を履歴に持たせる。
    float area_ratio = (output_size.x * output_size.y) / (input_size.x * input_size.y);
    float influence = sample_weight * max(frame_influence, 1.0 / (1.0 + float(history_frames) / area_ratio));
    float3 blended = YCoCgToRgb(lerp(clipped, center, influence));
    return float4(max(blended, 0.0), used_exposure);
}
