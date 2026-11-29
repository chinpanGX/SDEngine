// Depth Prepass と GBuffer が共有する頂点シェーダと定数の並び。同じ式で位置を求めるので、深度の比較 EQUAL で穴が出ない
// （どちらも precise）。
//
// ルート定数: 0 頂点バッファの番号  1 インデックスバッファの番号  2 アップロードのリング全体の番号
//             3 フレームの定数のバイトオフセット  4 物体の定数のバイトオフセット
//             5〜7 は Transparent だけが使う: 5 クラスタの出力のバッファの SRV の番号  6 ClusterConstants のバイトオフセット
//             7 PunctualLightGpu の並びのバイトオフセット  8 影の定数のバイトオフセット（ShadowConstants。Shadows.hlsli）
//             9 Toon のデバッグ表示  10 前フレームの変形後の頂点バッファの番号
//             11〜14 は Transparent だけが使う: 11 SH9  12 プリフィルタ済みキューブ  13 DFG の LUT  14 Reflection Probe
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
    uint toon_ambient_occlusion_index;  // 16 画面空間の AO の SRV の番号（Toon Forward だけが見る。無いときは 0xFFFFFFFF）
};

#include "Exposure.hlsli"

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
static const uint OBJECT_FLAGS = 160;     // uint4 flags, ...
static const uint OBJECT_FLAG_METALLIC_GLOSS_MAP = 1;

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
    return output;
}

#endif
