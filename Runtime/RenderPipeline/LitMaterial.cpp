#include "pch.h"

#include "RenderPipeline/LitMaterial.h"

namespace SDEngine::RenderPipeline
{
    LitMaterialGpu MakeLitMaterial(const GpuMaterial& material, const GpuModel& model, uint32_t white_texture)
    {
        LitMaterialGpu result;
        result.base_color = material.base_color_factor;
        result.base_texture = material.texture < model.textures.size() && model.textures[material.texture].IsValid()
                                  ? model.textures[material.texture].GetSrvIndex()
                                  : white_texture;
        result.metallic_gloss_texture = white_texture;
        result.occlusion_texture = white_texture;
        result.emission_texture = white_texture;
        result.alpha_cutoff = 0.5f;
        result.double_sided = material.double_sided;
        return result;
    }
}
