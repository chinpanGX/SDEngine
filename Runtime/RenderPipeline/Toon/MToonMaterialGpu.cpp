#include "pch.h"

#include "RenderPipeline/Toon/MToonMaterialGpu.h"

namespace SDEngine::RenderPipeline
{
    namespace
    {
        MToonTextureGpu MakeTexture(const Asset::MToonTextureRef& ref, std::span<const uint32_t> table,
                                    uint32_t white_texture)
        {
            MToonTextureGpu gpu;
            gpu.index = white_texture;
            if (ref.IsSet() && static_cast<size_t>(ref.texture) < table.size())
            {
                gpu.index = table[static_cast<size_t>(ref.texture)];
            }
            gpu.tex_coord =
                ref.transform_tex_coord >= 0 ? static_cast<uint32_t>(ref.transform_tex_coord) : ref.tex_coord;
            gpu.offset = ref.transform_offset;
            gpu.scale = ref.transform_scale;
            gpu.rotation = ref.transform_rotation;
            return gpu;
        }
    }

    void ApplyMToonScalars(MToonMaterialGpu& gpu, const Asset::MToonMaterialDesc& desc)
    {
        gpu.base_color = desc.base_color_factor;
        gpu.shade_color = desc.shade_color_factor;
        gpu.emission = desc.emissive_factor;
        gpu.matcap = desc.matcap_factor;
        gpu.rim_color = desc.parametric_rim_color_factor;
        gpu.shading_shift = desc.shading_shift_factor;
        gpu.shading_toony = desc.shading_toony_factor;
        gpu.gi_equalization = desc.gi_equalization_factor;
        gpu.rim_fresnel_power = desc.parametric_rim_fresnel_power_factor;
        gpu.rim_lift = desc.parametric_rim_lift_factor;
        gpu.rim_lighting_mix = desc.rim_lighting_mix_factor;
        gpu.alpha_cutoff = desc.alpha_cutoff;
        gpu.alpha_mask = desc.alpha_mode == Asset::AlphaMode::Mask;
        gpu.blend = desc.alpha_mode == Asset::AlphaMode::Blend;
        gpu.transparent_with_z_write = desc.transparent_with_z_write;
        gpu.render_queue_offset = desc.render_queue_offset_number;
        gpu.double_sided = desc.double_sided;
    }

    MToonMaterialGpu MakeMToonMaterial(const Asset::MToonMaterialDesc& desc,
                                       std::span<const uint32_t> texture_to_bindless, uint32_t white_texture)
    {
        MToonMaterialGpu gpu;
        ApplyMToonScalars(gpu, desc);
        gpu.base_texture = MakeTexture(desc.base_color_texture, texture_to_bindless, white_texture);
        gpu.shade_multiply_texture = MakeTexture(desc.shade_multiply_texture, texture_to_bindless, white_texture);
        gpu.shading_shift_texture = MakeTexture(desc.shading_shift_texture, texture_to_bindless, white_texture);
        gpu.shading_shift_texture_set = desc.shading_shift_texture.IsSet();
        gpu.shading_shift_texture_scale = desc.shading_shift_texture.scale;
        gpu.emissive_texture = MakeTexture(desc.emissive_texture, texture_to_bindless, white_texture);
        gpu.matcap_texture = MakeTexture(desc.matcap_texture, texture_to_bindless, white_texture);
        gpu.rim_multiply_texture = MakeTexture(desc.rim_multiply_texture, texture_to_bindless, white_texture);
        gpu.normal_texture = MakeTexture(desc.normal_texture, texture_to_bindless, white_texture);
        gpu.normal_texture_set = desc.normal_texture.IsSet();
        gpu.normal_texture_scale = desc.normal_texture.scale;
        gpu.outline_width_mode = desc.outline_width_mode;
        gpu.outline_width_factor = desc.outline_width_factor;
        gpu.outline_color = desc.outline_color_factor;
        gpu.outline_lighting_mix = desc.outline_lighting_mix_factor;
        gpu.outline_width_texture =
            MakeTexture(desc.outline_width_multiply_texture, texture_to_bindless, white_texture);
        return gpu;
    }
}
