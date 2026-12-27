// ゲーム内 UI の Image。頂点（32 バイト: 位置 float2、UV float2、色 float4）は、アップロードのリング
// （バイトアドレスバッファ）に三角形の順で書いてあり、SV_VertexID から bindless で引く（頂点バッファは使わない）。
// 位置は、描く大きさの px（左上が原点、Y は下向き）。
//
// 描く先はトーンマップのあとのリニアの絵（Rgba16Float）なので、アルファのブレンドはリニアの合成になる。
//
// ルート定数:
//   0: リング全体の SRV の番号    1: 頂点のリング内のバイトオフセット
//   2: テクスチャ（Texture2D。sRGB の形式）の番号    3: サンプラの番号
//   4 - 5: 位置に掛ける値（px から、クリップ空間へ）    6 - 7: 位置に足す値
cbuffer Constants : register(b0)
{
    uint ring_index;
    uint vertex_offset;
    uint texture_index;
    uint sampler_index;
    float2 scale;
    float2 translate;
};

struct Interpolants
{
    float4 position : SV_Position;
    float4 color : COLOR0;
    float2 uv : TEXCOORD0;
};

Interpolants VSMain(uint id : SV_VertexID)
{
    ByteAddressBuffer ring = ResourceDescriptorHeap[ring_index];
    const uint address = vertex_offset + id * 32;
    Interpolants output;
    output.position = float4(asfloat(ring.Load2(address)) * scale + translate, 0, 1);
    output.uv = asfloat(ring.Load2(address + 8));
    output.color = asfloat(ring.Load4(address + 16));
    return output;
}

float4 PSMain(Interpolants input) : SV_Target
{
    Texture2D<float4> source = ResourceDescriptorHeap[texture_index];
    SamplerState linear_sampler = SamplerDescriptorHeap[sampler_index];
    // UI の白は 1.0（HDR 出力では基準白）。1 を超える色は出さない。
    return saturate(source.Sample(linear_sampler, input.uv) * input.color);
}
