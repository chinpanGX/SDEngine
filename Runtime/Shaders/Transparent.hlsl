// パス 13: Transparent（FR-RND-03、D-RND-01、D-RND-04）。Surface Type が Transparent の Lit マテリアルを、Forward+（クラスタの
// ライトリスト）で Scene Color（HDR）に描く。出力は Premultiplied Alpha（色にアルファを掛けて書く。ブレンドは ONE、
// INV_SRC_ALPHA）。深度は読むだけ。環境光は EnvironmentIbl.hlsli、Directional は Deferred Lighting と同じ式。
//
// ルート定数は DrawCommon.hlsli のとおり（5〜7 がクラスタのライトリスト）。頂点シェーダは、ワールド座標も渡すので
// DrawCommon.hlsli の VSMain ではなく TransparentVS を使う。
#include "AerialPerspectiveCommon.hlsli"
#include "DrawCommon.hlsli"
#include "TransparentLighting.hlsli"

struct TransparentInterpolants
{
    float4 position : SV_Position;
    float3 world_position : TEXCOORD0;
    float3 world_normal : NORMAL;
    float2 uv : TEXCOORD1;
};

TransparentInterpolants TransparentVS(uint id : SV_VertexID)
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

    const float3 world_position = TransformAffine(position, 1.0, world0, world1, world2);
    TransparentInterpolants output;
    // ラスタライズの位置はジッタあり（不透明の深度とそろえる）。
    output.position = mul(float4(world_position, 1.0), LoadMatrix(ring, frame_ring_offset + FRAME_JITTERED_VIEW_PROJ));
    output.world_position = world_position;
    output.world_normal = TransformAffine(normal, 0.0, world0, world1, world2);
    output.uv = uv;
    return output;
}

float4 PSMain(TransparentInterpolants input, bool is_front_face : SV_IsFrontFace) : SV_Target
{
    ByteAddressBuffer ring = ResourceDescriptorHeap[frame_ring_index];
    const float3 camera_position = asfloat(ring.Load3(frame_ring_offset + FRAME_CAMERA));
    const uint sampler_index = ring.Load(frame_ring_offset + FRAME_CAMERA + 12);
    const float4 base_color = asfloat(ring.Load4(object_ring_offset + OBJECT_BASE_COLOR));
    const float4 emission_color = asfloat(ring.Load4(object_ring_offset + OBJECT_EMISSION));
    const float4 params = asfloat(ring.Load4(object_ring_offset + OBJECT_PARAMS));
    const uint4 textures = ring.Load4(object_ring_offset + OBJECT_TEXTURES);
    const uint flags = ring.Load(object_ring_offset + OBJECT_FLAGS);

    SamplerState linear_sampler = SamplerDescriptorHeap[sampler_index];
    Texture2D<float4> base_texture = ResourceDescriptorHeap[textures.x];
    Texture2D<float4> metallic_gloss_texture = ResourceDescriptorHeap[textures.y];
    Texture2D<float4> occlusion_texture = ResourceDescriptorHeap[textures.z];
    Texture2D<float4> emission_texture = ResourceDescriptorHeap[textures.w];

    const float4 albedo_alpha = base_color * base_texture.Sample(linear_sampler, input.uv);
    const float3 albedo = albedo_alpha.rgb;
    const float alpha = saturate(albedo_alpha.a);
    float metallic = params.x;
    float smoothness = params.y;
    if ((flags & OBJECT_FLAG_METALLIC_GLOSS_MAP) != 0)
    {
        const float4 metallic_gloss = metallic_gloss_texture.Sample(linear_sampler, input.uv);
        metallic = metallic_gloss.r;
        smoothness = metallic_gloss.a * params.y;
    }
    const float occlusion = lerp(1.0, occlusion_texture.Sample(linear_sampler, input.uv).g, params.z);
    const float3 emission = emission_color.rgb * emission_texture.Sample(linear_sampler, input.uv).rgb;

    float3 normal = normalize(input.world_normal);
    if (!is_front_face)
    {
        normal = -normal;
    }
    normal = ApplyLitNormalMap(ring, linear_sampler, normal, input.world_position, input.uv);
    TransparentSurface surface;
    surface.world_position = input.world_position;
    surface.normal = normal;
    surface.albedo = albedo;
    surface.metallic = metallic;
    surface.smoothness = smoothness;
    surface.occlusion = occlusion;
    surface.emission = emission;
    float3 color = ShadeTransparentLit(ring, surface, input.position);
    // 空気遠近（FR-TOD-04）。不透明と同じ LUT を引く。アルファは下でまとめて掛ける（散乱光にも掛かる）。
    if (aerial_perspective_index != AERIAL_PERSPECTIVE_NONE)
    {
        const float2 screen_uv = input.position.xy * asfloat(ring.Load2(frame_ring_offset + FRAME_SCREEN + 8));
        color = ApplyAerialPerspective(color, aerial_perspective_index, screen_uv,
                                       distance(camera_position, input.world_position));
    }
    color *= GetPreExposure(ring.Load(frame_ring_offset + FRAME_EXPOSURE)); // プリエクスポージャ（FR-PP-03）
    // Premultiplied Alpha。
    return float4(color * alpha, alpha);
}
