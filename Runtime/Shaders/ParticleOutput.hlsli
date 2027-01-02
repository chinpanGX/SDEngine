// 粒の絵の読み方と、重ね方ごとの出し方。光を受けない粒と受ける粒が使う。
#ifndef PARTICLE_OUTPUT_HLSLI
#define PARTICLE_OUTPUT_HLSLI

#include "AerialPerspectiveCommon.hlsli"
#include "DrawCommon.hlsli"
#include "ParticleGeometry.hlsli"
#include "ParticleSoft.hlsli"

// Asset の ParticleBlendMode と同じにする。
static const uint BLEND_PREMULTIPLY = 1;
static const uint BLEND_MULTIPLY = 3;

// 絵を分けたコマの色。隣のコマの色を混ぜない。
float4 SampleCell(Texture2D<float4> base_texture, SamplerState linear_sampler, uint2 sheet, uint2 cell, float2 uv)
{
    if (sheet.x == 1 && sheet.y == 1)
    {
        return base_texture.Sample(linear_sampler, uv);
    }
    float2 size;
    base_texture.GetDimensions(size.x, size.y);
    // これより粗いミップでは、1 つのテクセルに 2 つのコマが入る。切り捨てるのは、小数のミップが 1 つ粗いミップも
    // 混ぜるため。
    const float2 cell_size = size / float2(sheet);
    const float short_side = min(cell_size.x, cell_size.y);
    const float coarsest = short_side < 1.0 ? 0.0 : floor(log2(short_side));
    const float lod = min(base_texture.CalculateLevelOfDetail(linear_sampler, uv), coarsest);
    // 線形の補間が読むテクセルを、コマの中に収める。粗い方のミップのテクセルの半分だけ、端から離す。
    const float2 margin = 0.5 * exp2(ceil(lod)) / size;
    const float2 low = float2(cell) / float2(sheet) + margin;
    const float2 high = float2(cell + 1) / float2(sheet) - margin;
    // コマが狭くて収まらなければ、コマの中心を読む。
    const float2 center = (low + high) * 0.5;
    const float2 inside = float2(low.x <= high.x ? clamp(uv.x, low.x, high.x) : center.x,
                                 low.y <= high.y ? clamp(uv.y, low.y, high.y) : center.y);
    return base_texture.SampleLevel(linear_sampler, inside, lod);
}

// 境目のぼかし、空気遠近、透明度を、重ね方に合わせて掛ける。color は、画面に出す明るさの色（光の計算の結果なら、
// プリエクスポージャを掛けたもの）。position は SV_Position。
float4 ComposeParticle(ByteAddressBuffer ring, float3 color, float alpha, float4 position, float3 world_position)
{
    const uint blend = ring.Load(object_ring_offset + BATCH_MAX_SIZE + 8);
    const float2 soft = asfloat(ring.Load2(object_ring_offset + BATCH_SOFT));
    if (soft.y != 0.0)
    {
        const float fade = GetSoftParticleFade(ring, toon_ambient_occlusion_index, position.xy,
                                               world_position, soft);
        alpha *= fade;
        // Premultiply だけは、色に透明度を掛けずに出すので、色にも掛けないと境目に残る。
        if (blend == BLEND_PREMULTIPLY)
        {
            color *= fade;
        }
    }
    if (blend == BLEND_MULTIPLY)
    {
        // 描く先に掛ける。透明度 0 なら 1（変えない）。
        // アルファには、描く先が残る割合を出す（Scene Color のアルファに掛かる。背景が残っている割合）。
        // 割合は色ごとに違うが、アルファは 1 つなので、3 色の平均で近似する。
        const float3 factor = lerp(float3(1.0, 1.0, 1.0), color, alpha);
        return float4(factor, saturate(dot(factor, float3(1.0, 1.0, 1.0) / 3.0)));
    }
    // 散乱光は照明と同じ単位なので、プリエクスポージャを掛けてから足す。
    float3 scattering = float3(0.0, 0.0, 0.0);
    float transmittance = 1.0;
    if (aerial_perspective_index != AERIAL_PERSPECTIVE_NONE)
    {
        const float3 camera_position = asfloat(ring.Load3(frame_ring_offset + FRAME_CAMERA));
        const float2 screen_uv = position.xy * asfloat(ring.Load2(frame_ring_offset + FRAME_SCREEN + 8));
        const float4 aerial = SampleAerialPerspective(aerial_perspective_index, screen_uv,
                                                      distance(camera_position, world_position) * 0.001);
        scattering = aerial.rgb * GetPreExposure(ring.Load(frame_ring_offset + FRAME_EXPOSURE));
        transmittance = aerial.a;
    }
    // 散乱光には、どの重ね方でも透明度を掛ける（掛けないと、透明度 0 の所に四角が見える）。
    if (blend == BLEND_PREMULTIPLY)
    {
        return float4(color * transmittance + scattering * alpha, alpha);
    }
    return float4((color * transmittance + scattering) * alpha, alpha);
}

#endif
