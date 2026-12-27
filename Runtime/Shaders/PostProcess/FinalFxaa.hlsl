// Final のあとの FXAA。Final.hlsl が中間のテクスチャに書いた色に FXAA を掛け、Final と同じ符号化をして出力へ書く。
// ルート定数は Final と同じ（FinalConstants）。Film Grain と背景の色は Final で済んでいる。
#include "FinalCommon.hlsli"
#include "Fxaa.hlsli"

float4 PSMain(float4 position : SV_Position) : SV_Target
{
    Texture2D<float4> input = ResourceDescriptorHeap[input_index];
    uint input_width, input_height;
    input.GetDimensions(input_width, input_height);
    const float2 size = float2(input_width, input_height);
    float3 color = ApplyFxaa(input, GetSourcePosition(position.xy) / size, 1.0f / size);
    color = output_encoding >= OUTPUT_ENCODING_PQ ? max(color, 0.0f) : saturate(color);
    if (output_encoding == OUTPUT_ENCODING_LINEAR_HDR)
    {
        // UI を重ねる前の HDR。nit にする前の線形の値を中間のテクスチャに書く。
        return float4(color, 1.0f);
    }
    return EncodeFinalOutput(color, position.xy);
}
