// glTF メッシュの簡易描画（FR-RHI-06。Deferred 描画の骨格 FR-RND-01 までの仮のもの）。
// Directional ライト 1 灯の Lambert 拡散 + 定数の環境光。どちらにもベースカラー（係数 x テクスチャ）を掛ける。
// 光の色と強さは単位なしの係数で、露出は掛けない。線形の値をそのまま書く（sRGB への変換はポストプロセスで作る）。
//
// 頂点とインデックスは bindless のバイトアドレスバッファから引く（D-ENG-03）。頂点は 32 バイト:
// 位置 (float3)、法線 (float3)、UV (float2)。インデックスは uint32。描くのは DrawInstanced(インデックス数)。
// 行列は行ベクトル、行優先（v * World * ViewProj。02_規約）。
//
// ルート定数（24 個の 32 ビット値）:
//   0 - 15: ワールド行列    16 - 19: ベースカラーの係数
//   20: 頂点バッファの番号   21: インデックスバッファの番号
//   22: ベースカラーのテクスチャの番号   23: フレームの定数バッファの番号
cbuffer Constants : register(b0)
{
    row_major float4x4 world;
    float4 base_color_factor;
    uint vertex_buffer_index;
    uint index_buffer_index;
    uint texture_index;
    uint frame_buffer_index;
};

// フレームの定数バッファ（バイトアドレスバッファ）の並び。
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
    // 行優先の 4 行を、行ベクトルとして読む。
    return float4x4(asfloat(frame.Load4(FRAME_VIEW_PROJ + 0)), asfloat(frame.Load4(FRAME_VIEW_PROJ + 16)),
                    asfloat(frame.Load4(FRAME_VIEW_PROJ + 32)), asfloat(frame.Load4(FRAME_VIEW_PROJ + 48)));
}

Interpolants VSMain(uint id : SV_VertexID)
{
    ByteAddressBuffer vertices = ResourceDescriptorHeap[vertex_buffer_index];
    ByteAddressBuffer indices = ResourceDescriptorHeap[index_buffer_index];
    ByteAddressBuffer frame = ResourceDescriptorHeap[frame_buffer_index];

    const uint vertex_offset = indices.Load(id * 4) * 32;
    const float3 position = asfloat(vertices.Load3(vertex_offset));
    const float3 normal = asfloat(vertices.Load3(vertex_offset + 12));
    const float2 uv = asfloat(vertices.Load2(vertex_offset + 24));

    Interpolants output;
    output.position = mul(mul(float4(position, 1), world), LoadViewProj(frame));
    // 拡大縮小が一様でないときは法線の行列が要るが、いまは使わない。
    output.normal = mul(normal, (float3x3)world);
    output.uv = uv;
    return output;
}

float4 PSMain(Interpolants input) : SV_Target
{
    ByteAddressBuffer frame = ResourceDescriptorHeap[frame_buffer_index];
    const uint4 direction_and_sampler = frame.Load4(FRAME_LIGHT_DIRECTION);
    const float3 to_light = asfloat(direction_and_sampler.xyz);
    const uint sampler_index = direction_and_sampler.w;
    const float3 light_color = asfloat(frame.Load3(FRAME_LIGHT_COLOR));
    const float3 ambient = asfloat(frame.Load3(FRAME_AMBIENT));

    Texture2D<float4> base_texture = ResourceDescriptorHeap[texture_index];
    SamplerState linear_sampler = SamplerDescriptorHeap[sampler_index];
    const float4 base_color = base_color_factor * base_texture.Sample(linear_sampler, input.uv);
    // アルファが半分より小さい画素は捨てる（葉や鎖の抜き。glTF の alphaMode の違いは見ない。半透明の合成は FR-RND 以降）。
    clip(base_color.a - 0.5);

    const float3 normal = normalize(input.normal);
    const float3 lit = light_color * max(0, dot(normal, to_light)) + ambient;
    return float4(base_color.rgb * lit, 1);
}
