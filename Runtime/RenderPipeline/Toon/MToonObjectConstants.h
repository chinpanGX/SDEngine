#pragma once

#include <cstddef>
#include <cstdint>

#include "Core/Math.h"
#include "RenderPipeline/FrameConstants.h"
#include "RenderPipeline/Toon/MToonMaterialGpu.h"
#include "Shaders/MToonShading.h"

namespace SDEngine::RenderPipeline
{
    // MToon の物体 1 回の描画の定数（624 バイト）。MToon.hlsl の TOON_* と同じ並び。リングでは、通常の
    // ObjectConstants（176 バイト）MTOON_OBJECT_SLOTS 個分の場所を使う。
    struct MToonTextureConstants
    {
        uint32_t index;
        uint32_t tex_coord;
        float rotation;
        uint32_t padding;
        Float4 offset_scale; // xy offset、zw scale
    };
    static_assert(sizeof(MToonTextureConstants) == 32);

    struct MToonObjectConstants
    {
        Float4 world_column0;
        Float4 world_column1;
        Float4 world_column2;
        Float4 base_color;
        Float4 shade;    // xyz Shade の色、w shading_shift
        Float4 emission; // xyz Emission、w shading_toony
        Float4 matcap;   // xyz MatCap の係数、w gi_equalization
        Float4 rim;      // xyz Rim の色、w fresnel_power
        Float4 params;   // x rim_lift、y rim_lighting_mix、z alpha_cutoff、w exposure
        uint32_t alpha_mask;
        uint32_t shading_shift_texture_set;
        float shading_shift_texture_scale;
        uint32_t normal_texture_set;
        Float4 normal;          // x Normal Map の scale
        Float4 light_direction; // xyz 表面から光へ（正規化済み）
        Float4 light_color;     // xyz 色 × 強さ × 露出（ToonLightInput）
        Float4 ambient;         // x 空の SH9（AtmosphereLuts）に掛ける倍率（Environment Intensity）
        // base、shade_multiply、shading_shift、emissive、matcap、rim_multiply、normal の順。
        MToonTextureConstants textures[7];
        // 前のフレームのワールド行列（モーションベクトル用。Toon Forward が書く）。
        Float4 previous_world_column0;
        Float4 previous_world_column1;
        Float4 previous_world_column2;
        // アウトライン（Toon Outline が使う）。x 幅モード（0 なし、1 world、2 screen）、y 幅、z lighting_mix。
        Float4 outline;
        Float4 outline_color;
        MToonTextureConstants outline_width_texture; // G チャンネルが幅の係数
    };
    static_assert(sizeof(MToonObjectConstants) == 560); // リングで使う ObjectConstants の個数（切り上げ）。
    inline constexpr uint32_t MTOON_OBJECT_SLOTS =
        static_cast<uint32_t>((sizeof(MToonObjectConstants) + sizeof(ObjectConstants) - 1) / sizeof(ObjectConstants));
    static_assert(offsetof(MToonObjectConstants, normal) == 160);
    static_assert(offsetof(MToonObjectConstants, light_direction) == 176);
    static_assert(offsetof(MToonObjectConstants, light_color) == 192);
    static_assert(offsetof(MToonObjectConstants, ambient) == 208);
    static_assert(offsetof(MToonObjectConstants, base_color) == 48);
    static_assert(offsetof(MToonObjectConstants, params) == 128);
    static_assert(offsetof(MToonObjectConstants, alpha_mask) == 144);
    static_assert(offsetof(MToonObjectConstants, textures) == 224);
    static_assert(offsetof(MToonObjectConstants, previous_world_column0) == 448);
    static_assert(offsetof(MToonObjectConstants, outline) == 496);
    static_assert(offsetof(MToonObjectConstants, outline_color) == 512);
    static_assert(offsetof(MToonObjectConstants, outline_width_texture) == 528);

    // マテリアルと、ワールド行列と露出から、物体の定数を作る。環境光は、シェーダが空の SH9 を読み、
    // environment_intensity（Lighting ウィンドウの Environment Intensity）を掛ける。
    [[nodiscard]] inline MToonObjectConstants MakeMToonObjectConstants(const MToonMaterialGpu& m,
                                                                       const Matrix4x4& world,
                                                                       const Matrix4x4& previous_world, float exposure,
                                                                       const MToonLight& light,
                                                                       float environment_intensity) noexcept
    {
        MToonObjectConstants c = {};
        StoreAffineColumns(world, c.world_column0, c.world_column1, c.world_column2);
        StoreAffineColumns(previous_world, c.previous_world_column0, c.previous_world_column1,
                           c.previous_world_column2);
        c.base_color = m.base_color;
        c.shade = {m.shade_color.x, m.shade_color.y, m.shade_color.z, m.shading_shift};
        c.emission = {m.emission.x, m.emission.y, m.emission.z, m.shading_toony};
        c.matcap = {m.matcap.x, m.matcap.y, m.matcap.z, m.gi_equalization};
        c.rim = {m.rim_color.x, m.rim_color.y, m.rim_color.z, m.rim_fresnel_power};
        c.params = {m.rim_lift, m.rim_lighting_mix, m.alpha_cutoff, exposure};
        c.alpha_mask = m.alpha_mask ? 1u : 0u;
        c.shading_shift_texture_set = m.shading_shift_texture_set ? 1u : 0u;
        c.shading_shift_texture_scale = m.shading_shift_texture_scale;
        c.normal_texture_set = m.normal_texture_set ? 1u : 0u;
        c.normal = {m.normal_texture_scale, 0, 0, 0};
        c.light_direction = {light.direction.x, light.direction.y, light.direction.z, 0};
        c.light_color = {light.color.x, light.color.y, light.color.z, 0};
        c.ambient = {environment_intensity, 0, 0, 0};
        const MToonTextureGpu* const sources[7] = {
            &m.base_texture,   &m.shade_multiply_texture, &m.shading_shift_texture, &m.emissive_texture,
            &m.matcap_texture, &m.rim_multiply_texture,   &m.normal_texture};
        for (int i = 0; i < 7; ++i)
        {
            const MToonTextureGpu& t = *sources[i];
            c.textures[i] = {t.index, t.tex_coord, t.rotation, 0, {t.offset.x, t.offset.y, t.scale.x, t.scale.y}};
        }
        c.outline = {static_cast<float>(m.outline_width_mode), m.outline_width_factor, m.outline_lighting_mix, 0};
        c.outline_color = {m.outline_color.x, m.outline_color.y, m.outline_color.z, 0};
        {
            const MToonTextureGpu& t = m.outline_width_texture;
            c.outline_width_texture = {
                t.index, t.tex_coord, t.rotation, 0, {t.offset.x, t.offset.y, t.scale.x, t.scale.y}};
        }
        return c;
    }
}
