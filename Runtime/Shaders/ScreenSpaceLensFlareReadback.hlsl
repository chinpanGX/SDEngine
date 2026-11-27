// Screen Space Lens Flare の、読む位置の式を GPU で計算して読み戻す（FR-PP-06 のテスト用）。
// 出力は、フレアの出る uv（xy）と、そこからパスが読む元の uv（zw。光の uv に戻るはず）。
//
// ルート定数: 0 入力（StructuredBuffer<Input>）の SRV の番号  1 出力（RWStructuredBuffer<float4>）の UAV の番号  2 組の数
#include "PostProcess/ScreenSpaceLensFlare.hlsli"

struct Input
{
    float2 light_uv;
    float index;
    float starting_position;
    float scale;
    float direction; // +1 は First Flare、-1 は Secondary Flare（反転）
};

cbuffer TestConstants : register(b0)
{
    uint input_index;
    uint output_index;
    uint count;
};

[numthreads(64, 1, 1)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= count)
    {
        return;
    }
    StructuredBuffer<Input> input = ResourceDescriptorHeap[input_index];
    RWStructuredBuffer<float4> output = ResourceDescriptorHeap[output_index];
    const Input v = input[id.x];
    const float flare_scale = v.direction * LensFlareSampleScale(v.index, v.starting_position, v.scale);
    const float2 ghost = LensFlareGhostPosition(v.light_uv, flare_scale);
    output[id.x] = float4(ghost, LensFlareSourceUv(ghost, flare_scale));
}
