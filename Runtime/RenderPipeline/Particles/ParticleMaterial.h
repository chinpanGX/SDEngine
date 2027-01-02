#pragma once

#include <cstdint>

#include "Asset/ParticleMaterialDesc.h"
#include "Core/Math.h"

namespace SDEngine::RenderPipeline
{
    using ParticleBlendMode = Asset::ParticleBlendMode;
    using ParticleMaterialDesc = Asset::ParticleMaterialDesc;

    inline constexpr uint32_t NO_NORMAL_TEXTURE = 0xFFFFFFFFu;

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
        bool lit = false;
        // ここから下は、lit が偽なら使わない。
        float metallic = 0.0f;
        float smoothness = 0.5f;
        float normal_scale = 1.0f;
        // 法線の画像の SRV の番号。画像が無いときと読めないときは NO_NORMAL_TEXTURE。
        uint32_t normal_texture = NO_NORMAL_TEXTURE;
    };
}
