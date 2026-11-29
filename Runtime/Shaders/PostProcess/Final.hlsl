// Final のパス（FR-PP-01）。Uber の出力に、ディザ（IGN）と、出力の形式に合う符号化をして、出力へ書く。
//
// FR-PP-02: ディザの前に Film Grain を掛ける（D-PP-01）。
//
// ルート定数（FinalConstants と同じ並び）: 0 入力の SRV  1 出力の符号化（OUTPUT_ENCODING_*）  2 ディザをするか（0 か 1）
//   3 Film Grain のテクスチャの SRV  4 強さ（0 なら掛けない）  5 応答  6-7 テクスチャの UV の起点（フレームごと）
//   8-9 出力に書く範囲の左上（画素）  10-11 出力の 1 画素あたりの入力の画素の数（1 なら等倍）
//   12 Paper White（nit）  13 Min Nits  14 Max Nits（12-14 は HDR 出力のときだけ使う）
//   15 深度の SRV  16 背景の色を塗るか（0 か 1）  17-19 背景の色（リニア RGB）
//
// D-EDT-39: カメラの背景の色を塗るときは、何も描かれていない画素（深度 0。Reverse-Z）を、その色で置き換える。
// 露出とトーンマップ（Uber）のあとなので、どちらも通らない。Film Grain も掛けない。
//
// FR-PP-07: HDR 出力（HDR10 と scRGB）は、入力の 1.0 を Paper White の nit にし、Min / Max Nits で切ってから
// 符号化する。SDR のように 0 〜 1 に切らない。
//
// FR-GV-01: Game View は、Res の大きさで描いた絵を、パネルの中の範囲に伸縮して書く。
//
// FR-RND-10: FXAA のときは、PSMain が中間のテクスチャ（Rgba16Float）に書き、PSMainFxaa が FXAA を掛けて
// 符号化する。SDR は PSMain で符号化 0 とディザまで、HDR は符号化 4（nit にする前）までを済ませる。
#include "Dither.hlsli"
#include "Fxaa.hlsli"
#include "OutputEncoding.hlsli"
#include "Sampling.hlsli"

// C++ の OutputEncoding と同じ値。0 は線形のまま（_SRGB の形式は、書き込みで GPU が符号化する）。
static const uint OUTPUT_ENCODING_SRGB = 1;
static const uint OUTPUT_ENCODING_PQ = 2;
static const uint OUTPUT_ENCODING_SCRGB = 3;
static const uint OUTPUT_ENCODING_LINEAR_HDR = 4;

cbuffer FinalConstants : register(b0)
{
    uint input_index;
    uint output_encoding;
    uint dither;
    uint grain_index;
    float grain_intensity;
    float grain_response;
    float grain_offset_x;
    float grain_offset_y;
    float output_offset_x;
    float output_offset_y;
    float input_scale_x;
    float input_scale_y;
    float paper_white;
    float min_nits;
    float max_nits;
    uint background_depth_index;
    uint fill_background;
    float background_color_r;
    float background_color_g;
    float background_color_b;
};

float4 VSMain(uint id : SV_VertexID) : SV_Position
{
    const float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

float3 LinearToSrgb(float3 value)
{
    return select(value <= 0.0031308, value * 12.92, 1.055 * pow(value, 1.0 / 2.4) - 0.055);
}

float3 SrgbToLinear(float3 value)
{
    return select(value <= 0.04045, value / 12.92, pow((value + 0.055) / 1.055, 2.4));
}

// 出力の形式に合わせて符号化する（HDR は nit にしてから切る。SDR は sRGB とディザ）。
float4 EncodeFinalOutput(float3 color, float2 position)
{
    if (output_encoding >= OUTPUT_ENCODING_PQ)
    {
        const float3 nits = clamp(color * paper_white, min_nits, max_nits);
        if (output_encoding == OUTPUT_ENCODING_SCRGB)
        {
            // half に書くので、ディザは掛けない。
            return float4(EncodeScRgb(nits), 1.0f);
        }
        color = EncodePq(Rec709ToRec2020(nits));
        if (dither != 0)
        {
            // 10 ビットの 1 段の幅で、PQ の符号の値に足す。
            color += (InterleavedGradientNoise(position) - 0.5f) / 1023.0f;
        }
        return float4(saturate(color), 1.0f);
    }
    if (output_encoding == OUTPUT_ENCODING_SRGB)
    {
        color = LinearToSrgb(color);
    }
    if (dither != 0)
    {
        // ノイズは sRGB 空間で足す（URP の ApplyDithering）。出力が _SRGB の形式（符号化が 0）のときは、
        // 書き込みで GPU が符号化するので、いったん sRGB にして足し、線形へ戻す。
        const float noise = (InterleavedGradientNoise(position) - 0.5f) / 255.0f;
        if (output_encoding != OUTPUT_ENCODING_SRGB)
        {
            color = SrgbToLinear(saturate(LinearToSrgb(color) + noise));
        }
        else
        {
            color += noise;
        }
    }
    return float4(saturate(color), 1.0f);
}

// 出力の画素の位置から、入力の画素の位置へ（Game View の範囲と伸縮）。
float2 GetSourcePosition(float2 position)
{
    return (position - float2(output_offset_x, output_offset_y)) * float2(input_scale_x, input_scale_y);
}

float4 PSMainFxaa(float4 position : SV_Position) : SV_Target
{
    Texture2D<float4> input = ResourceDescriptorHeap[input_index];
    uint input_width, input_height;
    input.GetDimensions(input_width, input_height);
    const float2 size = float2(input_width, input_height);
    float3 color = ApplyFxaa(input, GetSourcePosition(position.xy) / size, 1.0f / size);
    color = output_encoding >= OUTPUT_ENCODING_PQ ? max(color, 0.0f) : saturate(color);
    return EncodeFinalOutput(color, position.xy);
}

float4 PSMain(float4 position : SV_Position) : SV_Target
{
    Texture2D<float4> input = ResourceDescriptorHeap[input_index];
    const float2 scale = float2(input_scale_x, input_scale_y);
    const float2 source = GetSourcePosition(position.xy);
    float3 color;
    if (scale.x == 1.0f && scale.y == 1.0f)
    {
        color = input.Load(int3(int2(source), 0)).rgb;
    }
    else
    {
        // shortcut: 双線形の 4 点だけなので、2 倍を超えて縮めるとエイリアスが出る,
        // Game View の縮小の画質が問題になったら、縮小の段を足す。
        uint input_width, input_height;
        input.GetDimensions(input_width, input_height);
        color = SampleBilinear(input, source / float2(input_width, input_height)).rgb;
    }
    // SDR は表示の範囲に切る。HDR 出力は 1 を超える値を残す（下で nit にしてから切る）。
    const bool hdr_output = output_encoding >= OUTPUT_ENCODING_PQ;
    color = hdr_output ? max(color, 0.0f) : saturate(color);
    if (grain_intensity > 0.0f)
    {
        // テクスチャは 1 テクセル 1 画素で、はみ出した分は巻き戻す。起点をフレームごとにずらす。
        Texture2D<float4> grain_texture = ResourceDescriptorHeap[grain_index];
        uint grain_width, grain_height;
        grain_texture.GetDimensions(grain_width, grain_height);
        const int2 size = int2(grain_width, grain_height);
        const int2 texel = (int2(position.xy) + int2(float2(grain_offset_x, grain_offset_y) * float2(size))) % size;
        const float grain = (grain_texture.Load(int3(texel, 0)).r - 0.5f) * 2.0f;
        // 暗い所ほど強く、明るい所ほど弱く（URP と同じ形）。
        const float luminance = saturate(dot(color, float3(0.2126f, 0.7152f, 0.0722f)));
        const float response = lerp(1.0f, 1.0f - sqrt(luminance), grain_response);
        color += color * grain * grain_intensity * response;
    }
    if (fill_background != 0)
    {
        // shortcut: 深度を書かない透明の物体、Bloom のにじみ、レンズの歪みは、背景の画素では上書きされて見えない、
        // 問題になったら、背景を透明のパスの前に Scene Color へ書いて、露出とトーンマップの逆変換を掛ける形に直す。
        Texture2D<float> depth_texture = ResourceDescriptorHeap[background_depth_index];
        if (depth_texture.Load(int3(int2(source), 0)) <= 0.0f)
        {
            color = float3(background_color_r, background_color_g, background_color_b);
        }
    }
    if (output_encoding == OUTPUT_ENCODING_LINEAR_HDR)
    {
        // FXAA の前の HDR。nit にする前の線形の値を中間のテクスチャに書く。
        return float4(color, 1.0f);
    }
    return EncodeFinalOutput(color, position.xy);
}
