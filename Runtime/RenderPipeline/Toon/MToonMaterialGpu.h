#pragma once

#include <cstdint>
#include <span>

#include "Asset/Vrm/MToonMaterialDesc.h"
#include "Core/Math.h"

namespace SDEngine::RenderPipeline
{
    // テクスチャ 1 つ分の GPU の値。bindless の番号と、KHR_texture_transform（UV の変換 offset、scale、rotation）。
    // テクスチャが無い欄は、白の内蔵テクスチャを指し、変換は単位。
    struct MToonTextureGpu
    {
        uint32_t index = 0;
        uint32_t tex_coord = 0;
        Float2 offset = {0, 0};
        Float2 scale = {1, 1};
        float rotation = 0.0f;
    };

    // MToonMaterialDesc（FR-TOON-01）の値と、テクスチャの bindless の番号。LitMaterialGpu と同じく、物体ごとの定数に
    // 描くたびにコピーするので、GPU のバッファは持たない。UV アニメーションとアウトラインは、この要件では使わない
    // （Q-TOON-03、FR-TOON-03）。
    struct MToonMaterialGpu
    {
        Float4 base_color = {1, 1, 1, 1};
        Float3 shade_color = {1, 1, 1};
        Float3 emission = {0, 0, 0};
        Float3 matcap = {1, 1, 1};
        Float3 rim_color = {0, 0, 0};
        float shading_shift = 0.0f;
        float shading_toony = 0.9f;
        float gi_equalization = 0.9f;
        float rim_fresnel_power = 5.0f;
        float rim_lift = 0.0f;
        float rim_lighting_mix = 1.0f;
        float alpha_cutoff = 0.5f;
        bool alpha_mask = false;
        bool double_sided = false;
        MToonTextureGpu base_texture;
        MToonTextureGpu shade_multiply_texture;
        MToonTextureGpu shading_shift_texture;
        // shading_shift_texture が指定されているか（無いときは白を引かず、0 を足す）と、その scale。
        bool shading_shift_texture_set = false;
        float shading_shift_texture_scale = 1.0f;
        MToonTextureGpu emissive_texture;
        MToonTextureGpu matcap_texture;
        MToonTextureGpu rim_multiply_texture;
        // Normal Map（線形で読む）。指定が無いときは normal_texture_set が false で、法線を変えない。
        MToonTextureGpu normal_texture;
        bool normal_texture_set = false;
        float normal_texture_scale = 1.0f;
    };

    // texture_to_bindless は、ModelData::textures の添字から bindless の番号への対応。範囲の外とテクスチャ無しは
    // white_texture。
    [[nodiscard]] MToonMaterialGpu MakeMToonMaterial(const Asset::MToonMaterialDesc& desc,
                                                     std::span<const uint32_t> texture_to_bindless,
                                                     uint32_t white_texture);
}
