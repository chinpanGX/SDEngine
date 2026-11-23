// glTF メッシュの簡易描画（FR-RHI-06。Deferred 描画の骨格 FR-RND-01 までの仮のもの）。
// Directional ライト 1 灯の Lambert 拡散 + 定数の環境光。どちらにもベースカラー（係数 x テクスチャ）を掛ける。
// 光の色と強さは単位なしの係数で、露出は掛けない。線形の値をそのまま書く（sRGB への変換はポストプロセスで作る）。
//
// 頂点とインデックスは bindless のバイトアドレスバッファから引く（D-ENG-03）。頂点は 32 バイト:
// 位置 (float3)、法線 (float3)、UV (float2)。インデックスは uint32。描くのは DrawInstanced(インデックス数)。
// 行列は行ベクトル、行優先（v * World * ViewProj。02_規約）。
//
// ルート定数（24 個の 32 ビット値）:
//   0 - 11: ワールド行列の列 0、1、2（列ごとに float4。最後の列は 0, 0, 0, 1 なので省く）
//   12 - 15: ベースカラーの係数
//   16: 頂点バッファの番号   17: インデックスバッファの番号
//   18: ベースカラーのテクスチャの番号
//   19: アップロードのリング全体の番号   20: リングの中のフレームの定数のバイトオフセット
//   21: エンティティの番号（IdPSMain が ID バッファへ書く。FR-SV-04。0 は無し）   22 - 23: 空き
cbuffer Constants : register(b0)
{
    float4 world_column0;
    float4 world_column1;
    float4 world_column2;
    float4 base_color_factor;
    uint vertex_buffer_index;
    uint index_buffer_index;
    uint texture_index;
    uint frame_ring_index;
    uint frame_ring_offset;
    uint entity_id;
    uint2 unused;
};

// フレームの定数は、アップロードのリング（バイトアドレスバッファ。D-ENG-09）の frame_ring_offset から、次の並びで置く。
//   0: ViewProj (64 バイト)   64: 光へ向かう向き (float3) + サンプラの番号 (uint)
//   80: 光の色 (float3)       96: 環境光 (float3)
static const uint FRAME_VIEW_PROJ = 0;
static const uint FRAME_LIGHT_DIRECTION = 64;
static const uint FRAME_LIGHT_COLOR = 80;
static const uint FRAME_AMBIENT = 96;

struct Interpolants
{
    float4 position : SV_Position;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
};

float4x4 LoadViewProj(ByteAddressBuffer frame)
{
    const uint base = frame_ring_offset + FRAME_VIEW_PROJ;
    // 行優先の 4 行を、行ベクトルとして読む。
    return float4x4(asfloat(frame.Load4(base + 0)), asfloat(frame.Load4(base + 16)),
                    asfloat(frame.Load4(base + 32)), asfloat(frame.Load4(base + 48)));
}

Interpolants VSMain(uint id : SV_VertexID)
{
    ByteAddressBuffer vertices = ResourceDescriptorHeap[vertex_buffer_index];
    ByteAddressBuffer indices = ResourceDescriptorHeap[index_buffer_index];
    ByteAddressBuffer frame = ResourceDescriptorHeap[frame_ring_index];

    const uint vertex_offset = indices.Load(id * 4) * 32;
    const float3 position = asfloat(vertices.Load3(vertex_offset));
    const float3 normal = asfloat(vertices.Load3(vertex_offset + 12));
    const float2 uv = asfloat(vertices.Load2(vertex_offset + 24));

    Interpolants output;
    const float4 local = float4(position, 1);
    const float3 world_position =
        float3(dot(local, world_column0), dot(local, world_column1), dot(local, world_column2));
    output.position = mul(float4(world_position, 1), LoadViewProj(frame));
    // 拡大縮小が一様でないときは法線の行列が要るが、いまは使わない。
    output.normal =
        float3(dot(normal, world_column0.xyz), dot(normal, world_column1.xyz), dot(normal, world_column2.xyz));
    output.uv = uv;
    return output;
}

float4 PSMain(Interpolants input) : SV_Target
{
    ByteAddressBuffer frame = ResourceDescriptorHeap[frame_ring_index];
    const uint4 direction_and_sampler = frame.Load4(frame_ring_offset + FRAME_LIGHT_DIRECTION);
    const float3 to_light = asfloat(direction_and_sampler.xyz);
    const uint sampler_index = direction_and_sampler.w;
    const float3 light_color = asfloat(frame.Load3(frame_ring_offset + FRAME_LIGHT_COLOR));
    const float3 ambient = asfloat(frame.Load3(frame_ring_offset + FRAME_AMBIENT));

    Texture2D<float4> base_texture = ResourceDescriptorHeap[texture_index];
    SamplerState linear_sampler = SamplerDescriptorHeap[sampler_index];
    const float4 base_color = base_color_factor * base_texture.Sample(linear_sampler, input.uv);
    // アルファが半分より小さい画素は捨てる（葉や鎖の抜き。glTF の alphaMode の違いは見ない。半透明の合成は FR-RND 以降）。
    clip(base_color.a - 0.5);

    const float3 normal = normalize(input.normal);
    const float3 lit = light_color * max(0, dot(normal, to_light)) + ambient;
    return float4(base_color.rgb * lit, 1);
}

// 選択アウトラインのマスク（FR-SV-02）。選んだメッシュが覆う画素を、白（アルファ 1）で塗る。頂点は VSMain と同じ。
float4 MaskPSMain(Interpolants input) : SV_Target
{
    return float4(1, 1, 1, 1);
}

// ID バッファ（FR-SV-04。R32_UINT）。メッシュが覆う画素に、エンティティの番号を書く。頂点は VSMain と同じ。
// 通常の描画（PSMain）と同じに、アルファが半分より小さい画素は捨てる（見えている画素と、選べるものをそろえる）。
uint IdPSMain(Interpolants input) : SV_Target
{
    ByteAddressBuffer frame = ResourceDescriptorHeap[frame_ring_index];
    const uint sampler_index = frame.Load(frame_ring_offset + FRAME_LIGHT_DIRECTION + 12);
    Texture2D<float4> base_texture = ResourceDescriptorHeap[texture_index];
    SamplerState linear_sampler = SamplerDescriptorHeap[sampler_index];
    clip(base_color_factor.a * base_texture.Sample(linear_sampler, input.uv).a - 0.5);
    return entity_id;
}
