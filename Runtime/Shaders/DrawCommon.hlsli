// Depth Prepass と GBuffer が共有する頂点シェーダと定数の並び。同じ式で位置を求めるので、深度の比較 EQUAL で穴が出ない
// （どちらも precise）。
//
// ルート定数: 0 頂点バッファの番号  1 インデックスバッファの番号  2 アップロードのリング全体の番号
//             3 フレームの定数のバイトオフセット  4 物体の定数のバイトオフセット
//             5〜7 は Transparent だけが使う: 5 クラスタの出力のバッファの SRV の番号  6 ClusterConstants のバイトオフセット
//             7 PunctualLightGpu の並びのバイトオフセット  8 影の定数のバイトオフセット（ShadowConstants。Shadows.hlsli）
//             9 Toon のデバッグ表示  10 前フレームの変形後の頂点バッファの番号
//             11 SH9（Transparent と MToon が使う）
//             12〜14 は Transparent だけが使う: 12 プリフィルタ済みキューブ  13 DFG の LUT  14 Reflection Probe
// フレームの定数と物体の定数は、RenderPipeline/FrameConstants.h と同じ並び。
#ifndef DRAW_COMMON_HLSLI
#define DRAW_COMMON_HLSLI

cbuffer DrawConstants : register(b0)
{
    uint vertex_buffer_index;
    uint index_buffer_index;
    uint frame_ring_index;
    uint frame_ring_offset;
    uint object_ring_offset;
    uint cluster_buffer_index;
    uint cluster_constants_offset;
    uint punctual_lights_offset;
    uint shadow_ring_offset;
    uint toon_debug_view;  // MTOON_DEBUG_*（FR-DBG-09。Toon 以外のシェーダは見ない）
    uint previous_vertex_buffer_index;  // 前フレームの変形後の頂点（FR-ANIM-03。MToon の頂点シェーダだけが見る）
    uint sh_index;
    uint prefilter_index;
    uint dfg_index;
    uint probe_index;
    uint aerial_perspective_index;  // 15 空気遠近の LUT の UAV の番号（Transparent だけが見る。無いときは AERIAL_PERSPECTIVE_NONE）
    uint toon_ambient_occlusion_index;  // 16 画面空間の AO の SRV の番号（Toon Forward だけが見る。無いときは 0xFFFFFFFF）。粒は、不透明の深度の写しの SRV の番号として読む
};

#include "Exposure.hlsli"
#include "MToonShading.h"

static const uint FRAME_VIEW_PROJ = 0;
static const uint FRAME_PREVIOUS_VIEW_PROJ = 64;
static const uint FRAME_INVERSE_VIEW_PROJ = 128;
static const uint FRAME_CAMERA = 192;           // float3 カメラの位置 + uint サンプラの番号
static const uint FRAME_LIGHT_DIRECTION = 208;  // float3 光へ向かう向き
static const uint FRAME_LIGHT_RADIANCE = 224;   // float3 色 x 強さ
static const uint FRAME_SCREEN = 240;           // float4 幅、高さ、1 / 幅、1 / 高さ
static const uint FRAME_EXPOSURE = 236;         // uint 露出のバッファの SRV の番号（FR-PP-03。0 なら掛けない）
// ジッタを掛けたビュー射影。SV_Position だけに使う。TAA でないときは FRAME_VIEW_PROJ と同じ値。
static const uint FRAME_JITTERED_VIEW_PROJ = 256;
static const uint FRAME_JITTER = 320;           // float2 ジッタ（画素。左上が原点、y は下向き）

static const uint OBJECT_WORLD = 0;            // float4 x 3（列 0、1、2）
static const uint OBJECT_PREVIOUS_WORLD = 48;  // float4 x 3
static const uint OBJECT_BASE_COLOR = 96;
static const uint OBJECT_EMISSION = 112;
static const uint OBJECT_PARAMS = 128;    // metallic, smoothness, occlusion_strength, alpha_cutoff
static const uint OBJECT_TEXTURES = 144;  // uint4 base, metallic_gloss, occlusion, emission
static const uint OBJECT_FLAGS = 160;     // uint flags, uint normal のテクスチャ, float normal の強さ（_BumpScale）
static const uint OBJECT_FLAG_METALLIC_GLOSS_MAP = 1;
static const uint OBJECT_FLAG_NORMAL_MAP = 2;

float4x4 LoadMatrix(ByteAddressBuffer buffer, uint offset)
{
    return float4x4(asfloat(buffer.Load4(offset)), asfloat(buffer.Load4(offset + 16)),
                    asfloat(buffer.Load4(offset + 32)), asfloat(buffer.Load4(offset + 48)));
}

struct Interpolants
{
    float4 position : SV_Position;
    float3 world_normal : NORMAL;
    float2 uv : TEXCOORD0;
    float4 clip : TEXCOORD1;
    float4 previous_clip : TEXCOORD2;
    float3 world_position : TEXCOORD3;  // 法線マップの接線を UV の微分から作るため
};

float3 TransformAffine(float3 value, float w, float4 column0, float4 column1, float4 column2)
{
    const float4 v = float4(value, w);
    return float3(dot(v, column0), dot(v, column1), dot(v, column2));
}

Interpolants VSMain(uint id : SV_VertexID)
{
    ByteAddressBuffer vertices = ResourceDescriptorHeap[vertex_buffer_index];
    ByteAddressBuffer indices = ResourceDescriptorHeap[index_buffer_index];
    ByteAddressBuffer ring = ResourceDescriptorHeap[frame_ring_index];

    const uint vertex_offset = indices.Load(id * 4) * 32;
    const float3 position = asfloat(vertices.Load3(vertex_offset));
    const float3 normal = asfloat(vertices.Load3(vertex_offset + 12));
    const float2 uv = asfloat(vertices.Load2(vertex_offset + 24));

    const float4 world0 = asfloat(ring.Load4(object_ring_offset + OBJECT_WORLD));
    const float4 world1 = asfloat(ring.Load4(object_ring_offset + OBJECT_WORLD + 16));
    const float4 world2 = asfloat(ring.Load4(object_ring_offset + OBJECT_WORLD + 32));
    const float4 previous0 = asfloat(ring.Load4(object_ring_offset + OBJECT_PREVIOUS_WORLD));
    const float4 previous1 = asfloat(ring.Load4(object_ring_offset + OBJECT_PREVIOUS_WORLD + 16));
    const float4 previous2 = asfloat(ring.Load4(object_ring_offset + OBJECT_PREVIOUS_WORLD + 32));

    precise float3 world_position = TransformAffine(position, 1.0, world0, world1, world2);
    precise float4 clip = mul(float4(world_position, 1.0), LoadMatrix(ring, frame_ring_offset + FRAME_VIEW_PROJ));
    const float3 previous_position = TransformAffine(position, 1.0, previous0, previous1, previous2);

    Interpolants output;
    // ラスタライズの位置だけジッタを掛ける。モーションベクトル用の clip はジッタなし。
    precise float4 jittered_clip =
        mul(float4(world_position, 1.0), LoadMatrix(ring, frame_ring_offset + FRAME_JITTERED_VIEW_PROJ));
    output.position = jittered_clip;
    output.clip = clip;
    output.previous_clip =
        mul(float4(previous_position, 1.0), LoadMatrix(ring, frame_ring_offset + FRAME_PREVIOUS_VIEW_PROJ));
    // 拡大縮小が一様でないときの法線の行列は、まだ使わない。
    output.world_normal = TransformAffine(normal, 0.0, world0, world1, world2);
    output.uv = uv;
    output.world_position = world_position;
    return output;
}

// 法線マップ（接線空間、緑は +Y）で、形状の法線（ワールド、正規化済み）を傾ける。頂点に接線が無いので、接線は UV
// の微分から作る（MToon.hlsl と同じ Khronos の式。UV が鏡像の面の向きは見ない）。式は MToon の Normal Map と同じ
// （xy に強さを掛ける）なので、同じ関数を使う。
float3 ApplyNormalTexture(uint texture_index, float scale, SamplerState texture_sampler, float3 normal,
                          float3 world_position, float2 uv)
{
    const float3 dp1 = ddx(world_position);
    const float3 dp2 = ddy(world_position);
    const float2 duv1 = ddx(uv);
    const float2 duv2 = ddy(uv);
    const float det = duv1.x * duv2.y - duv2.x * duv1.y;
    float3 tangent = (duv2.y * dp1 - duv1.y * dp2) / (abs(det) > 1e-12 ? det : 1e-12);
    tangent = tangent - normal * dot(normal, tangent);
    tangent = dot(tangent, tangent) > 1e-20 ? normalize(tangent) : normalize(cross(normal, float3(0.0, 1.0, 0.01)));
    Texture2D<float4> normal_texture = ResourceDescriptorHeap[texture_index];
    MToonNormalMapInput map_input;
    map_input.normal = normal;
    map_input.tangent = tangent;
    map_input.bitangent = cross(normal, tangent);
    map_input.sampled = normal_texture.Sample(texture_sampler, uv).rgb;
    map_input.scale = scale;
    return MToonApplyNormalMap(map_input);
}

// Lit の法線マップ（_BumpMap）を掛ける。マップが無いマテリアルは、そのまま返す。
float3 ApplyLitNormalMap(ByteAddressBuffer ring, SamplerState texture_sampler, float3 normal, float3 world_position,
                         float2 uv)
{
    const uint3 flags = ring.Load3(object_ring_offset + OBJECT_FLAGS);
    if ((flags.x & OBJECT_FLAG_NORMAL_MAP) == 0)
    {
        return normal;
    }
    return ApplyNormalTexture(flags.y, asfloat(flags.z), texture_sampler, normal, world_position, uv);
}

#endif
