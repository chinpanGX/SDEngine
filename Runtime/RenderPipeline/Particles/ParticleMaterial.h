#pragma once

#include <cstdint>

#include "Asset/ParticleMaterialDesc.h"
#include "Core/Math.h"

namespace SDEngine::RenderPipeline
{
    using ParticleBlendMode = Asset::ParticleBlendMode;
    using ParticleMaterialDesc = Asset::ParticleMaterialDesc;

    // 粒を描く側に渡す、粒用の材質の値。
    struct ParticleMaterialGpu
    {
        ParticleBlendMode blend_mode = ParticleBlendMode::Alpha;
        Float4 base_color = {1.0f, 1.0f, 1.0f, 1.0f};
        Float4 emission_color = {0.0f, 0.0f, 0.0f, 1.0f};
        // SRV の番号。画像が無いときと読めないときは、白の 1 x 1。
        uint32_t base_texture = 0;
        bool soft_particles_enabled = false;
        float soft_near_fade = 0.0f;
        float soft_far_fade = 1.0f;
    };
}
