// ビューポート内の Dear ImGui の描画（FR-SV-02。D-ENG-08）。ImGui の頂点（ImDrawVert、20 バイト: 位置 float2、UV float2、
// 色 uint32 RGBA8）とインデックス（16 ビット）は、アップロードのリング（バイトアドレスバッファ。D-ENG-09）に書いてあり、
// SV_VertexID から bindless で引く（頂点バッファは使わない）。
//
// ルート定数（24 個の 32 ビット値）:
//   0: リング全体の SRV の番号    1: 頂点のリング内のバイトオフセット    2: インデックスのリング内のバイトオフセット
//   3: テクスチャ（Texture2D）の番号    4: サンプラの番号
//   5: 最初のインデックス（ImDrawCmd::IdxOffset）    6: 頂点の番号の足し算（ImDrawCmd::VtxOffset）    7: 空き
//   8 - 9: 位置に掛ける値（画面の座標から、クリップ空間へ）    10 - 11: 位置に足す値
cbuffer Constants : register(b0)
{
    uint ring_index;
    uint vertex_offset;
    uint index_offset;
    uint texture_index;
    uint sampler_index;
    uint first_index;
    uint base_vertex;
    uint unused;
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
    // 16 ビットのインデックスを、4 バイト境目の読み込みから取り出す。
    const uint index_address = index_offset + (first_index + id) * 2;
    const uint index_word = ring.Load(index_address & ~3u);
    const uint index = ((index_address & 2u) != 0) ? (index_word >> 16) : (index_word & 0xFFFFu);

    const uint vertex_address = vertex_offset + (base_vertex + index) * 20;
    const float2 position = asfloat(ring.Load2(vertex_address));
    const float2 uv = asfloat(ring.Load2(vertex_address + 8));
    const uint packed_color = ring.Load(vertex_address + 16);

    Interpolants output;
    output.position = float4(position * scale + translate, 0, 1);
    // R が最下位バイト。
    output.color = float4((packed_color >> 0) & 0xFF, (packed_color >> 8) & 0xFF, (packed_color >> 16) & 0xFF,
                          (packed_color >> 24) & 0xFF) /
                   255.0;
    output.uv = uv;
    return output;
}

float4 PSMain(Interpolants input) : SV_Target
{
    Texture2D<float4> source = ResourceDescriptorHeap[texture_index];
    SamplerState linear_sampler = SamplerDescriptorHeap[sampler_index];
    return input.color * source.Sample(linear_sampler, input.uv);
}
