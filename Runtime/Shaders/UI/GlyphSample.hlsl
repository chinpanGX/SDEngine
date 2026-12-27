// 字の見本とテストだけに使う。1 回の描画で 1 字の四角を描く。
// ルート定数: 0 = アトラスの番号、1 = 空き、2-3 = マスの左上、4-5 = 画像の大きさ、
// 6-7 = 四角の左上（画素。Y は下）、8-9 = 四角の大きさ（画素）、10-11 = 描画先の大きさ、12-15 = 色。
// 画像の大きさが 0 のときは、字を読まずに四角を塗りつぶす。
#include "GlyphSdf.hlsli"

cbuffer Constants : register(b0)
{
    uint atlas_index;
    uint unused;
    uint2 cell;
    uint2 image_size;
    float2 rectangle_position;
    float2 rectangle_size;
    float2 target_size;
    float4 color;
};

struct Interpolants
{
    float4 position : SV_Position;
    float2 local : TEXCOORD0;
};

Interpolants VSMain(uint id : SV_VertexID)
{
    // 2 つの三角形（左上、右上、左下、左下、右上、右下）。
    static const float2 CORNERS[6] = {float2(0, 0), float2(1, 0), float2(0, 1),
                                      float2(0, 1), float2(1, 0), float2(1, 1)};
    const float2 corner = CORNERS[id];
    const float2 pixel = rectangle_position + corner * rectangle_size;
    Interpolants output;
    output.position = float4(pixel.x / target_size.x * 2.0 - 1.0, 1.0 - pixel.y / target_size.y * 2.0, 0, 1);
    output.local = corner * float2(image_size);
    return output;
}

float4 PSMain(Interpolants input) : SV_Target
{
    Texture2D<float> atlas = ResourceDescriptorHeap[atlas_index];
    const float coverage = GlyphCoverage(atlas, cell, image_size, input.local);
    // 画像の大きさが 0 なら、四角を塗りつぶす（見本の下地）。
    return float4(color.rgb, color.a * (image_size.x == 0 ? 1.0 : coverage));
}
