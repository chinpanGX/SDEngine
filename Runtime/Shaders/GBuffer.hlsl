// パス 2: GBuffer（D-RND-01、D-RND-02）。Lit マテリアルを GBuffer0〜3 と Motion Vectors に書く。深度は Depth Prepass
// の値と EQUAL で比べ、書かない。頂点シェーダは DrawCommon.hlsli の VSMain。
#include "DrawCommon.hlsli"
#include "GBufferEncoding.hlsli"

struct GBufferOutput
{
    float4 gbuffer0 : SV_Target0;  // R8G8B8A8_SRGB: Albedo、Material Flags
    float4 gbuffer1 : SV_Target1;  // R8G8B8A8_UNORM: Metallic（R）、Occlusion（A）
    float4 gbuffer2 : SV_Target2;  // R8G8B8A8_UNORM: Normal（八面体 24bit）、Smoothness（A）
    float4 gbuffer3 : SV_Target3;  // R16G16B16A16_FLOAT: Emission
    float2 motion : SV_Target4;    // R16G16_FLOAT: 今のフレームの位置 - 前のフレームの位置（UV の単位）
};

GBufferOutput PSMain(Interpolants input)
{
    ByteAddressBuffer ring = ResourceDescriptorHeap[frame_ring_index];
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

    const float4 albedo = base_color * base_texture.Sample(linear_sampler, input.uv);
    // Depth Prepass と同じ式。
    clip(albedo.a - params.w);

    // URP の Lit と同じ: _MetallicGlossMap があれば、R が Metallic、A が Smoothness の倍率。
    float metallic = params.x;
    float smoothness = params.y;
    if ((flags & OBJECT_FLAG_METALLIC_GLOSS_MAP) != 0)
    {
        const float4 metallic_gloss = metallic_gloss_texture.Sample(linear_sampler, input.uv);
        metallic = metallic_gloss.r;
        smoothness = metallic_gloss.a * params.y;
    }
    // URP の Lit と同じ: Occlusion は G チャンネルを、強さで 1 と混ぜる。
    const float occlusion = lerp(1.0, occlusion_texture.Sample(linear_sampler, input.uv).g, params.z);
    const float3 emission = emission_color.rgb * emission_texture.Sample(linear_sampler, input.uv).rgb;

    const float2 current_ndc = input.clip.xy / input.clip.w;
    const float2 previous_ndc = input.previous_clip.xy / input.previous_clip.w;
    // NDC の y は上向き、UV の v は下向きなので、y の符号を反転する。
    const float2 motion = float2(current_ndc.x - previous_ndc.x, previous_ndc.y - current_ndc.y) * 0.5;

    const float3 normal =
        ApplyLitNormalMap(ring, linear_sampler, normalize(input.world_normal), input.world_position, input.uv);

    GBufferOutput output;
    output.gbuffer0 = float4(albedo.rgb, 0.0);
    output.gbuffer1 = float4(saturate(metallic), 0.0, 0.0, saturate(occlusion));
    output.gbuffer2 = float4(EncodeNormalOct24(normal), saturate(smoothness));
    output.gbuffer3 = float4(emission, 0.0);
    output.motion = motion;
    return output;
}
