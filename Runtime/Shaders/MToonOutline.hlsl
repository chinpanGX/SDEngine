// パス 10: Toon Outline（FR-TOON-04）。トゥーンの裏面を法線方向へ膨らませて描く（前面カリングの PSO）。
// Scene Color、深度、モーションベクトルへ書く（D-RND-10）。幅は MToonOutline.h（CPU のテストと共通）。
#include "MToon.hlsl"
#include "MToonOutline.h"

// 幅テクスチャの G を、頂点シェーダで引く（勾配が無いので LOD 0）。
float SampleOutlineWidth(ByteAddressBuffer ring, SamplerState texture_sampler, float2 uv)
{
    const uint base = object_ring_offset + TOON_OUTLINE_TEXTURE;
    const uint4 head = ring.Load4(base);
    const float4 transform = asfloat(ring.Load4(base + 16));
    const float rotation = asfloat(head.z);
    const float2 scaled = uv * transform.zw;
    float sine;
    float cosine;
    sincos(rotation, sine, cosine);
    const float2 rotated = float2(cosine * scaled.x + sine * scaled.y, -sine * scaled.x + cosine * scaled.y);
    Texture2D<float4> texture = ResourceDescriptorHeap[head.x];
    return texture.SampleLevel(texture_sampler, rotated + transform.xy, 0).g;
}

ToonInterpolants OutlineVS(uint id : SV_VertexID)
{
    ByteAddressBuffer vertices = ResourceDescriptorHeap[vertex_buffer_index];
    ByteAddressBuffer indices = ResourceDescriptorHeap[index_buffer_index];
    ByteAddressBuffer ring = ResourceDescriptorHeap[frame_ring_index];

    const uint vertex_offset = indices.Load(id * 4) * 32;
    const float3 position = asfloat(vertices.Load3(vertex_offset));
    const float3 normal = asfloat(vertices.Load3(vertex_offset + 12));
    const float2 uv = asfloat(vertices.Load2(vertex_offset + 24));
    ByteAddressBuffer previous_vertices = ResourceDescriptorHeap[previous_vertex_buffer_index];
    const float3 previous_bind = asfloat(previous_vertices.Load3(vertex_offset));
    const float3 previous_normal_bind = asfloat(previous_vertices.Load3(vertex_offset + 12));

    const float4 world0 = asfloat(ring.Load4(object_ring_offset + OBJECT_WORLD));
    const float4 world1 = asfloat(ring.Load4(object_ring_offset + OBJECT_WORLD + 16));
    const float4 world2 = asfloat(ring.Load4(object_ring_offset + OBJECT_WORLD + 32));
    const float4 previous0 = asfloat(ring.Load4(object_ring_offset + TOON_PREVIOUS_WORLD));
    const float4 previous1 = asfloat(ring.Load4(object_ring_offset + TOON_PREVIOUS_WORLD + 16));
    const float4 previous2 = asfloat(ring.Load4(object_ring_offset + TOON_PREVIOUS_WORLD + 32));

    const float4 outline = asfloat(ring.Load4(object_ring_offset + TOON_OUTLINE));
    const uint sampler_index = ring.Load(frame_ring_offset + FRAME_CAMERA + 12);
    SamplerState texture_sampler = SamplerDescriptorHeap[sampler_index];
    const float width_g = SampleOutlineWidth(ring, texture_sampler, uv);
    const float4x4 view_projection = LoadMatrix(ring, frame_ring_offset + FRAME_VIEW_PROJ);
    const float4x4 previous_view_projection = LoadMatrix(ring, frame_ring_offset + FRAME_PREVIOUS_VIEW_PROJ);

    const float3 world_normal = normalize(TransformAffine(normal, 0.0, world0, world1, world2));
    float3 world_position = TransformAffine(position, 1.0, world0, world1, world2);
    float3 previous_position = TransformAffine(previous_bind, 1.0, previous0, previous1, previous2);
    // 前の位置は、前フレームの法線で膨らます（FR-ANIM-03）。
    const float3 previous_world_normal =
        normalize(TransformAffine(previous_normal_bind, 0.0, previous0, previous1, previous2));
    float4 clip_position;
    float4 previous_clip_position;
    // Outline Only（FR-DBG-09）: 実寸（Factor 0.0008 m は遠景で 1 画素未満）だと線が途切れて見えるので、画面で 1.5 画素の幅に固定する。
    const bool debug_outline_only = toon_debug_view == MTOON_DEBUG_OUTLINE_ONLY;
    if (outline.x == MTOON_OUTLINE_SCREEN || debug_outline_only)
    {
        // 画面での向きは、法線を投影した NDC の向き。縦横比を掛けて、ピクセルでの向きにする。
        const float4 screen = asfloat(ring.Load4(frame_ring_offset + FRAME_SCREEN));
        const float aspect = screen.x / screen.y;
        const float2 projected = mul(float4(world_normal, 0.0), view_projection).xy;
        const float2 previous_projected = mul(float4(previous_world_normal, 0.0), previous_view_projection).xy;
        const float width_factor = debug_outline_only ? 1.5 / screen.y : outline.y;
        const float3 offset =
            MToonOutlineOffsetScreen(float3(projected.x * aspect, projected.y, 0.0), width_factor, width_g, aspect);
        const float3 previous_offset = MToonOutlineOffsetScreen(
            float3(previous_projected.x * aspect, previous_projected.y, 0.0), width_factor, width_g, aspect);
        clip_position = mul(float4(world_position, 1.0), view_projection);
        previous_clip_position = mul(float4(previous_position, 1.0), previous_view_projection);
        clip_position.xy += offset.xy * clip_position.w;
        previous_clip_position.xy += previous_offset.xy * previous_clip_position.w;
    }
    else
    {
        const float3 offset = MToonOutlineOffsetWorld(world_normal, outline.y, width_g);
        world_position += offset;
        previous_position += MToonOutlineOffsetWorld(previous_world_normal, outline.y, width_g);
        clip_position = mul(float4(world_position, 1.0), view_projection);
        previous_clip_position = mul(float4(previous_position, 1.0), previous_view_projection);
    }

    ToonInterpolants output;
    // ラスタライズの位置だけジッタを掛ける。ジッタは x と y に w の定数倍を足すだけなので、ジッタなしの
    // 位置に、ジッタありとなしの射影の差（w に比例）を足す。画面で膨らます分は clip_position に入っている。
    const float4 unjittered_base = mul(float4(world_position, 1.0), view_projection);
    const float4 jittered_base =
        mul(float4(world_position, 1.0), LoadMatrix(ring, frame_ring_offset + FRAME_JITTERED_VIEW_PROJ));
    output.position = clip_position + (jittered_base - unjittered_base);
    output.clip_position = clip_position;
    output.previous_clip_position = previous_clip_position;
    output.world_position = world_position;
    output.world_normal = world_normal;
    output.uv = uv;
    return output;
}

ToonForwardOutput OutlinePS(ToonInterpolants input)
{
    ByteAddressBuffer ring = ResourceDescriptorHeap[frame_ring_index];
    const float3 outline_color = asfloat(ring.Load3(object_ring_offset + TOON_OUTLINE_COLOR));
    const float lighting_mix = asfloat(ring.Load(object_ring_offset + TOON_OUTLINE + 8));
    const float exposure =
        asfloat(ring.Load(object_ring_offset + TOON_PARAMS + 12)) * GetPreExposure(ring.Load(frame_ring_offset + FRAME_EXPOSURE));
    const float3 light_color = asfloat(ring.Load3(object_ring_offset + TOON_LIGHT_COLOR)) * exposure;
    ToonForwardOutput output;
    // アルファの 0 は、この画素に背景の色が残っていない印（Scene Color のアルファは、背景が残っている割合）。
    output.color =
        float4(ToonExposureCompensate(outline_color * lerp(float3(1, 1, 1), light_color, lighting_mix)), 0.0);
    if (toon_debug_view == MTOON_DEBUG_OUTLINE_ONLY)
    {
        // Outline Only（FR-DBG-09）: 線の色が背景と同じ暗さでも見えるよう、白で出す（Tonemap を打ち消して値をそのまま出す）。
        output.color = float4(ToonExposureCompensate(PbrNeutralInverse(float3(0.9, 0.9, 0.9))), 0.0);
    }
    const float2 current_ndc = input.clip_position.xy / input.clip_position.w;
    const float2 previous_ndc = input.previous_clip_position.xy / input.previous_clip_position.w;
    output.motion = float2(current_ndc.x - previous_ndc.x, previous_ndc.y - current_ndc.y) * 0.5;
    return output;
}
