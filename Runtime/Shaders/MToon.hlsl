// MToon（VRMC_materials_mtoon 1.0）を、Scene Color（HDR）へ Forward+ で描く（FR-TOON-02、D-TOON-04）。
// Deferred Lighting のあと、Transparent の前に呼ぶ。式は MToonShading.h（C++ の参照実装と同じ）。
// 光は Directional 1 つと、クラスタのライトリストの Point と Spot を 1 灯ずつ MToonDirectLight で足す。環境光は
// 空の SH9（AtmosphereLuts。ルート定数の sh_index）。光と環境光の倍率は、物体の定数で渡す（ToonLightInput）。
// Scene Color に書く前に露出で割る（ToonExposureCompensate）。
//
// ルート定数は DrawCommon.hlsli のとおり。物体の定数は MToonObjectConstants（RenderPipeline/Toon）の並び。
// 頂点の形式は 32 バイト（位置、法線、UV 0）。UV 1 以降は無いので、テクスチャの tex_coord は見ない。接線も無いので、
// Normal Map の接線は UV の微分から作る。
#include "ClusteredLighting.hlsli"
#include "DrawCommon.hlsli"
#include "MToonShading.h"
#include "PbrNeutral.hlsli"
#include "Shadows.hlsli"

static const uint TOON_BASE_COLOR = 48;
static const uint TOON_SHADE = 64;      // xyz Shade の色、w shading_shift
static const uint TOON_EMISSION = 80;   // xyz Emission、w shading_toony
static const uint TOON_MATCAP = 96;     // xyz MatCap の係数、w gi_equalization
static const uint TOON_RIM = 112;       // xyz Rim の色、w fresnel_power
static const uint TOON_PARAMS = 128;    // x rim_lift, y rim_lighting_mix, z alpha_cutoff, w exposure
static const uint TOON_FLAGS = 144;     // x alpha_mask, y shading_shift のテクスチャの有無, z その scale, w Normal Map の有無
static const uint TOON_NORMAL = 160;    // x Normal Map の scale
static const uint TOON_LIGHT_DIR = 176; // xyz 表面から光へ
static const uint TOON_LIGHT_COLOR = 192; // xyz 色 x 強さ x 露出
static const uint TOON_AMBIENT = 208;   // x 空の SH9 に掛ける倍率（Environment Intensity）
static const uint TOON_TEXTURES = 224;  // 1 つ 32 バイト x 7（base, shade, shift, emissive, matcap, rim, normal）
static const uint TOON_TEXTURE_STRIDE = 32;
static const uint TOON_PREVIOUS_WORLD = 448; // 前のフレームのワールド行列（float4 x 3。モーションベクトル用）
static const uint TOON_OUTLINE = 496;         // x 幅モード（0 なし、1 world、2 screen）、y 幅、z lighting_mix
static const uint TOON_OUTLINE_COLOR = 512;   // xyz アウトラインの色
static const uint TOON_OUTLINE_TEXTURE = 528; // 幅テクスチャ（32 バイト。G チャンネルが幅の係数）

struct ToonInterpolants
{
    float4 position : SV_Position;
    float3 world_position : TEXCOORD0;
    float3 world_normal : NORMAL;
    float2 uv : TEXCOORD1;
    float4 clip_position : TEXCOORD2;
    float4 previous_clip_position : TEXCOORD3;
};

// Toon Forward が書く 2 つの出力。モーションベクトルは GBuffer.hlsl と同じ（NDC の差。y は下向き）。
struct ToonForwardOutput
{
    float4 color : SV_Target0;
    float2 motion : SV_Target1;
};

ToonInterpolants MToonVS(uint id : SV_VertexID)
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

    const float4 previous0 = asfloat(ring.Load4(object_ring_offset + TOON_PREVIOUS_WORLD));
    const float4 previous1 = asfloat(ring.Load4(object_ring_offset + TOON_PREVIOUS_WORLD + 16));
    const float4 previous2 = asfloat(ring.Load4(object_ring_offset + TOON_PREVIOUS_WORLD + 32));

    // 位置の式は DrawCommon.hlsli の VSMain と同じ（precise）。Depth Prepass の深度と、Toon Forward の深度を、
    // ビットまで一致させる（深度比較は EQUAL。MToonDepth.hlsl もこの頂点シェーダを使う）。
    precise float3 world_position = TransformAffine(position, 1.0, world0, world1, world2);
    precise float4 clip_position = mul(float4(world_position, 1.0), LoadMatrix(ring, frame_ring_offset + FRAME_VIEW_PROJ));
    // 前の位置は、前フレームの変形後の頂点 × 前のワールド行列（スキン無しでは今と同じバッファ）。
    ByteAddressBuffer previous_vertices = ResourceDescriptorHeap[previous_vertex_buffer_index];
    const float3 previous_bind = asfloat(previous_vertices.Load3(vertex_offset));
    const float3 previous_position = TransformAffine(previous_bind, 1.0, previous0, previous1, previous2);
    ToonInterpolants output;
    // ラスタライズの位置だけジッタを掛ける（DrawCommon.hlsli の VSMain と同じ式）。
    precise float4 jittered_position =
        mul(float4(world_position, 1.0), LoadMatrix(ring, frame_ring_offset + FRAME_JITTERED_VIEW_PROJ));
    output.position = jittered_position;
    output.clip_position = clip_position;
    output.previous_clip_position =
        mul(float4(previous_position, 1.0), LoadMatrix(ring, frame_ring_offset + FRAME_PREVIOUS_VIEW_PROJ));
    output.world_position = world_position;
    output.world_normal = TransformAffine(normal, 0.0, world0, world1, world2);
    output.uv = uv;
    return output;
}

// KHR_texture_transform を掛けた UV でテクスチャを引く。slot は TOON_TEXTURES の中の番号。
float4 SampleToonTexture(ByteAddressBuffer ring, SamplerState texture_sampler, uint slot, float2 uv)
{
    const uint base = object_ring_offset + TOON_TEXTURES + slot * TOON_TEXTURE_STRIDE;
    const uint4 head = ring.Load4(base);
    const float4 transform = asfloat(ring.Load4(base + 16));
    const float rotation = asfloat(head.z);
    const float2 scaled = uv * transform.zw;
    float sine;
    float cosine;
    sincos(rotation, sine, cosine);
    const float2 rotated = float2(cosine * scaled.x + sine * scaled.y, -sine * scaled.x + cosine * scaled.y);
    Texture2D<float4> texture = ResourceDescriptorHeap[head.x];
    return texture.Sample(texture_sampler, rotated + transform.xy);
}

// 色（露出で割る前の HDR を、露出で補正したもの）とアルファを返す。MASK は clip する。
// ambient_occlusion_index は画面空間の AO の SRV の番号。TOON_AO_NONE なら AO を読まない。
static const uint TOON_AO_NONE = 0xFFFFFFFF;
float3 ShadeToon(ToonInterpolants input, bool is_front_face, uint ambient_occlusion_index, out float alpha)
{
    ByteAddressBuffer ring = ResourceDescriptorHeap[frame_ring_index];
    const float3 camera_position = asfloat(ring.Load3(frame_ring_offset + FRAME_CAMERA));
    const uint sampler_index = ring.Load(frame_ring_offset + FRAME_CAMERA + 12);
    const float3 to_light = asfloat(ring.Load3(object_ring_offset + TOON_LIGHT_DIR));
    const float3 light_color = asfloat(ring.Load3(object_ring_offset + TOON_LIGHT_COLOR));
    const float4 base_color = asfloat(ring.Load4(object_ring_offset + TOON_BASE_COLOR));
    const float4 shade = asfloat(ring.Load4(object_ring_offset + TOON_SHADE));
    const float4 emission = asfloat(ring.Load4(object_ring_offset + TOON_EMISSION));
    const float4 matcap = asfloat(ring.Load4(object_ring_offset + TOON_MATCAP));
    const float4 rim = asfloat(ring.Load4(object_ring_offset + TOON_RIM));
    const float4 params = asfloat(ring.Load4(object_ring_offset + TOON_PARAMS));
    const uint4 flags = ring.Load4(object_ring_offset + TOON_FLAGS);
    // 光に掛ける露出。CPU の params.w（1）に、前のフレームの露出（プリエクスポージャ。FR-PP-03）を掛ける。
    const float exposure = params.w * GetPreExposure(ring.Load(frame_ring_offset + FRAME_EXPOSURE));

    SamplerState texture_sampler = SamplerDescriptorHeap[sampler_index];
    const float4 base_sample = SampleToonTexture(ring, texture_sampler, 0, input.uv);
    alpha = base_color.a * base_sample.a;
    if (flags.x != 0)
    {
        clip(alpha - params.z);
    }

    float3 normal = normalize(input.world_normal);
    if (!is_front_face)
    {
        normal = -normal;
    }
    if (flags.w != 0)
    {
        // 接線は UV の微分から作る（Khronos の式。ddy の向きの符号に依らない）。
        // shortcut: UV が鏡像（左右反転）の面の向きは見ない。頂点に接線を持たせるとき（FR-TOON の後続）に直す。
        const float3 dp1 = ddx(input.world_position);
        const float3 dp2 = ddy(input.world_position);
        const float2 duv1 = ddx(input.uv);
        const float2 duv2 = ddy(input.uv);
        const float det = duv1.x * duv2.y - duv2.x * duv1.y;
        MToonNormalMapInput map_input;
        map_input.normal = normal;
        float3 tangent = (duv2.y * dp1 - duv1.y * dp2) / (abs(det) > 1e-12 ? det : 1e-12);
        tangent = tangent - normal * dot(normal, tangent);
        tangent = dot(tangent, tangent) > 1e-20 ? normalize(tangent) : normalize(cross(normal, float3(0.0, 1.0, 0.01)));
        map_input.tangent = tangent;
        map_input.bitangent = cross(normal, tangent);
        map_input.sampled = SampleToonTexture(ring, texture_sampler, 6, input.uv).rgb;
        map_input.scale = asfloat(ring.Load(object_ring_offset + TOON_NORMAL));
        normal = MToonApplyNormalMap(map_input);
    }
    const float3 view = normalize(camera_position - input.world_position);

    MToonSurface surface;
    surface.normal = normal;
    surface.view = view;
    surface.lit_color = base_color.rgb * base_sample.rgb;
    surface.shade_color = shade.rgb * SampleToonTexture(ring, texture_sampler, 1, input.uv).rgb;
    surface.emission = emission.rgb * SampleToonTexture(ring, texture_sampler, 3, input.uv).rgb;
    surface.shading_shift = shade.w;
    if (flags.y != 0)
    {
        surface.shading_shift += SampleToonTexture(ring, texture_sampler, 2, input.uv).r * asfloat(flags.z);
    }
    surface.shading_toony = emission.w;
    surface.gi_equalization = matcap.w;
    surface.rim_color = rim.rgb;
    surface.rim_fresnel_power = rim.w;
    surface.rim_lift = params.x;
    surface.rim_lighting_mix = params.y;
    surface.rim_multiply = SampleToonTexture(ring, texture_sampler, 5, input.uv).rgb;

    // MatCap の UV: 視線に直交する、ワールドの上を保った基底。MatCap のテクスチャが無いときは、係数が 0。
    const float3 world_view_x = normalize(float3(view.z, 0.0, -view.x));
    const float3 world_view_y = cross(view, world_view_x);
    const float2 matcap_uv = float2(dot(world_view_x, normal), dot(world_view_y, normal)) * 0.5 + 0.5;
    const uint matcap_index = ring.Load(object_ring_offset + TOON_TEXTURES + 4 * TOON_TEXTURE_STRIDE);
    Texture2D<float4> matcap_texture = ResourceDescriptorHeap[matcap_index];
    surface.matcap = matcap.rgb * matcap_texture.Sample(texture_sampler, matcap_uv).rgb;

    // 直接光。Directional。
    float3 direct = float3(0.0, 0.0, 0.0);
    MToonLight main_light;
    {
        main_light.direction = to_light;
        main_light.color = light_color * exposure;
        main_light.shadow_attenuation = SampleDirectionalShadow(ring, shadow_ring_offset, input.world_position);
        direct += MToonDirectLight(surface, main_light);
    }

    // Point と Spot（クラスタのライトリスト）。
    const ClusterConstants cluster_constants = LoadClusterConstants(ring, cluster_constants_offset);
    ByteAddressBuffer clusters = ResourceDescriptorHeap[cluster_buffer_index];
    const float view_depth = mul(float4(input.world_position, 1.0), cluster_constants.view).z;
    const uint cluster_index = ComputeClusterIndex(cluster_constants, uint2(input.position.xy), view_depth);
    const uint count = min(clusters.Load(CLUSTER_COUNTS_OFFSET + cluster_index * 4), MAX_LIGHTS_PER_CLUSTER);
    const uint index_base = CLUSTER_INDICES_OFFSET + cluster_index * MAX_LIGHTS_PER_CLUSTER * 4;
    for (uint i = 0; i < count; ++i)
    {
        const uint base = punctual_lights_offset + clusters.Load(index_base + i * 4) * 64;
        const float4 position_range = asfloat(ring.Load4(base));
        const float3 light_vector = position_range.xyz - input.world_position;
        const float distance = length(light_vector);
        if (distance >= position_range.w)
        {
            continue;
        }
        const float3 light_direction = light_vector / max(distance, 1e-4);
        float attenuation = DistanceAttenuation(distance, position_range.w);
        const bool is_spot = ring.Load(base + 52) == 1;
        if (is_spot)
        {
            const float spot_angle_scale = asfloat(ring.Load(base + 28));
            const float3 spot_direction = asfloat(ring.Load3(base + 32));
            const float spot_angle_offset = asfloat(ring.Load(base + 44));
            attenuation *= SpotAttenuation(dot(-light_direction, spot_direction), spot_angle_scale, spot_angle_offset);
        }
        MToonLight light;
        light.direction = light_direction;
        light.color = asfloat(ring.Load3(base + 16)) * exposure * attenuation;
        light.shadow_attenuation = SamplePunctualShadow(ring, shadow_ring_offset, ring.Load(base + 56), is_spot,
                                                        position_range.xyz, input.world_position);
        direct += MToonDirectLight(surface, light);
    }

    // 環境光: 空の SH9（Lit の SampleIblDiffuse と同じバッファ。向きで変わる）に、Environment Intensity と露出を掛ける。
    RWStructuredBuffer<float4> sky_sh = ResourceDescriptorHeap[sh_index];
    const float ambient_scale = asfloat(ring.Load(object_ring_offset + TOON_AMBIENT)) * exposure;
    MToonSh9 sh9;
    [unroll] for (uint k = 0; k < 9; ++k)
    {
        sh9.c[k] = sky_sh[k].rgb * ambient_scale;
    }
    // 画面空間の AO は環境光にだけ掛ける（Lit の Deferred Lighting と同じ）。
    if (ambient_occlusion_index != TOON_AO_NONE)
    {
        Texture2D<float> ambient_occlusion = ResourceDescriptorHeap[ambient_occlusion_index];
        const float ao = ambient_occlusion.Load(int3(input.position.xy, 0));
        [unroll] for (uint m = 0; m < 9; ++m)
        {
            sh9.c[m] *= ao;
        }
    }

    if (toon_debug_view != MTOON_DEBUG_OFF)
    {
        // 式の途中の値（FR-DBG-09）。Tonemap の露出の掛け算と PBR Neutral を打ち消して、値をそのまま出す
        // （Toon は Tonemap より前の Scene Color に描くため、逆関数で戻す）。
        const float3 term = MToonDebugTerm((int)toon_debug_view, surface, main_light, direct, sh9);
        return ToonExposureCompensate(PbrNeutralInverse(term));
    }
    return ToonExposureCompensate(MToonShadeCombine(surface, direct, sh9));
}

// Toon Forward（OPAQUE と MASK。深度 EQUAL）。Scene Color とモーションベクトルへ書く。
ToonForwardOutput PSMain(ToonInterpolants input, bool is_front_face : SV_IsFrontFace)
{
    float alpha;
    ToonForwardOutput output;
    // アルファの 0 は、この画素に背景の色が残っていない印（Scene Color のアルファは、背景が残っている割合）。
    output.color = float4(ShadeToon(input, is_front_face, toon_ambient_occlusion_index, alpha), 0.0);
    const float2 current_ndc = input.clip_position.xy / input.clip_position.w;
    const float2 previous_ndc = input.previous_clip_position.xy / input.previous_clip_position.w;
    output.motion = float2(current_ndc.x - previous_ndc.x, previous_ndc.y - current_ndc.y) * 0.5;
    return output;
}

// Transparent（BLEND）。Premultiplied Alpha で Scene Color へ重ねる（Transparent.hlsl と同じ）。
float4 PSMainTransparent(ToonInterpolants input, bool is_front_face : SV_IsFrontFace) : SV_Target
{
    float alpha;
    // 半透明は不透明の深度から作った AO と合わないので、AO を掛けない。
    const float3 color = ShadeToon(input, is_front_face, TOON_AO_NONE, alpha);
    return float4(color * alpha, alpha);
}
