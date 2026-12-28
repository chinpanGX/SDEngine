// Final のパス（FR-PP-01）。Uber の出力に、ディザ（IGN）と、出力の形式に合う符号化をして、出力へ書く。
//
// FR-PP-02: ディザの前に Film Grain を掛ける（D-PP-01）。
//
// ルート定数と、出力の符号化は FinalCommon.hlsli（FXAA のパスと共有する）。
//
// D-EDT-39: カメラの背景の色を塗るときは、何も描かれていない画素（深度 0。Reverse-Z）を、その色で置き換える。
// 露出とトーンマップ（Uber）のあとなので、どちらも通らない。Film Grain も掛けない。
//
// FR-GV-01: Game View は、Res の大きさで描いた絵を、パネルの中の範囲に伸縮して書く。
//
// FXAA のときは、このパスが中間のテクスチャ（Rgba16Float）に書き、FinalFxaa.hlsl が FXAA を掛けて符号化する。
// SDR はこのパスで符号化 0 とディザまで、HDR は符号化 4（nit にする前）までを済ませる。
#include "FinalCommon.hlsli"
#include "Sampling.hlsli"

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
        // 輝度に応じた粒の強さ。Unity の Post-processing Stack v1（933df23、MIT）の Grain の式。1 - sqrt(輝度) を
        // Response で混ぜて、色に比例する量を足す。輝度は Rec.709 の係数で求め、粒は 0 を中心にした値を使う。
        const float luminance = saturate(dot(color, float3(0.2126f, 0.7152f, 0.0722f)));
        const float darkness = 1.0f - sqrt(luminance);
        const float response = lerp(1.0f, darkness, grain_response);
        color += color * grain * grain_intensity * response;
    }
    if (fill_background != 0)
    {
        // shortcut: 深度を書かない透明の物体、Bloom のにじみ、レンズの歪みは、背景の画素では上書きされて見えない、
        // 問題になったら、背景を透明のパスの前に Scene Color へ書いて、露出とトーンマップの逆変換を掛ける形に直す。
        Texture2D<float> depth_texture = ResourceDescriptorHeap[background_depth_index];
        // アップスケール中（FR-RND-08）は深度が内部解像度なので、画素の位置を深度の大きさに合わせる。等倍なら同じ位置。
        uint depth_width, depth_height, color_width, color_height;
        depth_texture.GetDimensions(depth_width, depth_height);
        input.GetDimensions(color_width, color_height);
        float2 depth_source = source;
        if (depth_width != color_width || depth_height != color_height)
        {
            depth_source = source * float2(depth_width, depth_height) / float2(color_width, color_height);
        }
        if (depth_texture.Load(int3(int2(depth_source), 0)) <= 0.0f)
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
