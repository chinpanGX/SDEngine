// ゲーム内 UI の Image と Text。頂点（44 バイト: 位置 float2、UV float2、色 float4、マス uint、マスの大きさ uint、
// 奥行き float）は、アップロードのリング（バイトアドレスバッファ）に三角形の順で書いてあり、SV_VertexID から
// bindless で引く（頂点バッファは使わない）。
// 位置は、描く大きさの px（左上が原点、Y は下向き）。奥行きは、World Space の UI（VSWorldMain）だけが読む。
//
// 画面の UI の描く先はトーンマップのあとのリニアの絵（Rgba16Float）なので、アルファのブレンドはリニアの合成になる。
// World Space の UI の描く先は Scene Color。露出を掛けた値が入っているので、露出を掛けずにそのまま書くと、
// UI の色は露出によらず同じ値になる。
//
// ルート定数:
//   0: リング全体の SRV の番号    1: 頂点のリング内のバイトオフセット
//   2: テクスチャ（Texture2D。sRGB の形式）の番号。文字では、字のアトラスの番号    3: サンプラの番号
//   4 - 19: px からクリップ空間への行列（行ベクトル。1 行ずつ）。画面にも、Scene View の板にも同じ形で渡す。
//           VSWorldMain では、px と奥行きからワールドへの行列
//   20: フレームの定数のリング内のバイトオフセット（VSWorldMain だけが読む）
//
// 文字は PSText で描く。Image と同じ分岐に入れずに入口を分けるのは、字の縁の幅を決める画面の微分を、
// 分岐の中で求めないため。
#include "UI/GlyphSdf.hlsli"

cbuffer Constants : register(b0)
{
    uint ring_index;
    uint vertex_offset;
    uint texture_index;
    uint sampler_index;
    float4 pixel_to_clip_row0;
    float4 pixel_to_clip_row1;
    float4 pixel_to_clip_row2;
    float4 pixel_to_clip_row3;
    uint frame_ring_offset;
};

static const uint VERTEX_STRIDE = 44;
// DrawCommon.hlsli の FRAME_JITTERED_VIEW_PROJ と同じにする（DrawCommon.hlsli はメッシュ用の定数と入口を
// 持つので、ここには読み込めない）。
static const uint FRAME_JITTERED_VIEW_PROJ = 256;

struct Interpolants
{
    float4 position : SV_Position;
    float4 color : COLOR0;
    float2 uv : TEXCOORD0;
    // 字だけが使う。アトラスのマスの左上と、画像の大きさ（テクセル）。
    nointerpolation uint2 cell : TEXCOORD1;
    nointerpolation uint2 cell_size : TEXCOORD2;
};

// 位置のほかの値を読む。position は呼ぶ側が入れる。
Interpolants LoadAttributes(ByteAddressBuffer ring, uint address)
{
    Interpolants output;
    output.position = 0;
    output.uv = asfloat(ring.Load2(address + 8));
    output.color = asfloat(ring.Load4(address + 16));
    const uint2 packed = ring.Load2(address + 32);
    output.cell = uint2(packed.x & 0xFFFF, packed.x >> 16);
    output.cell_size = uint2(packed.y & 0xFFFF, packed.y >> 16);
    return output;
}

Interpolants VSMain(uint id : SV_VertexID)
{
    ByteAddressBuffer ring = ResourceDescriptorHeap[ring_index];
    const uint address = vertex_offset + id * VERTEX_STRIDE;
    Interpolants output = LoadAttributes(ring, address);
    const float4x4 pixel_to_clip =
        float4x4(pixel_to_clip_row0, pixel_to_clip_row1, pixel_to_clip_row2, pixel_to_clip_row3);
    output.position = mul(float4(asfloat(ring.Load2(address)), 0, 1), pixel_to_clip);
    return output;
}

// World Space の UI。px と奥行きをワールドへ移し、カメラの行列で写す。
Interpolants VSWorldMain(uint id : SV_VertexID)
{
    ByteAddressBuffer ring = ResourceDescriptorHeap[ring_index];
    const uint address = vertex_offset + id * VERTEX_STRIDE;
    Interpolants output = LoadAttributes(ring, address);
    const float4x4 pixel_to_world =
        float4x4(pixel_to_clip_row0, pixel_to_clip_row1, pixel_to_clip_row2, pixel_to_clip_row3);
    const float depth = asfloat(ring.Load(address + 40));
    const float4 world = mul(float4(asfloat(ring.Load2(address)), depth, 1), pixel_to_world);
    // ラスタライズの位置はジッタあり（不透明の深度とそろえる）。
    const uint matrix_address = frame_ring_offset + FRAME_JITTERED_VIEW_PROJ;
    const float4x4 view_proj =
        float4x4(asfloat(ring.Load4(matrix_address)), asfloat(ring.Load4(matrix_address + 16)),
                 asfloat(ring.Load4(matrix_address + 32)), asfloat(ring.Load4(matrix_address + 48)));
    output.position = mul(world, view_proj);
    return output;
}

float4 PSMain(Interpolants input) : SV_Target
{
    Texture2D<float4> source = ResourceDescriptorHeap[texture_index];
    SamplerState linear_sampler = SamplerDescriptorHeap[sampler_index];
    // UI の白は 1.0（HDR 出力では基準白）。1 を超える色は出さない。
    return saturate(source.Sample(linear_sampler, input.uv) * input.color);
}

// 字。uv は、字の画像の左上からのテクセルの位置。
float4 PSText(Interpolants input) : SV_Target
{
    Texture2D<float> atlas = ResourceDescriptorHeap[texture_index];
    const float coverage = GlyphCoverage(atlas, input.cell, input.cell_size, input.uv);
    // 塗る割合は、アルファにだけ掛ける（ブレンドが色に掛けるので、色にも掛けると縁が暗くなる）。
    return saturate(float4(input.color.rgb, input.color.a * coverage));
}
