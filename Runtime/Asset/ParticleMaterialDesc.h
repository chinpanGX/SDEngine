#pragma once

#include <cstdint>

#include "Core/Math.h"
#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Asset
{
    // URP の粒用の材質の _Blend と同じ値。
    enum class ParticleBlendMode : int32_t
    {
        Alpha = 0,
        Premultiply = 1,
        Additive = 2,
        Multiply = 3,
    };

    enum class ParticleShading : uint8_t
    {
        Unlit,
        Lit,
    };

    // 粒用の材質（Particles/Unlit と Particles/Lit）の .mat から読んだ値。無いプロパティは、ここの既定値。
    struct ParticleMaterialDesc
    {
        ParticleBlendMode blend_mode = ParticleBlendMode::Alpha;
        // リニア。
        Float4 base_color = {1.0f, 1.0f, 1.0f, 1.0f};
        // 既定の絵は、エンジンの資源の GUID と番号で引く。GUID だけでは、ほかの資源と区別できない。
        AssetRef base_map;
        // リニア、HDR。1 より大きい値も持つ。黒なら光らない。a は使わない。
        Float4 emission_color = {0.0f, 0.0f, 0.0f, 1.0f};
        // 不透明の物との境目をぼかすか（Soft Particles）。
        bool soft_particles_enabled = false;
        // 不透明の物との深度の差（m）。near 以下で消え、far 以上で元の濃さ。
        float soft_near_fade = 0.0f;
        float soft_far_fade = 1.0f;
        ParticleShading shading = ParticleShading::Unlit;
        // ここから下は、Unlit では使わない。
        float metallic = 0.0f;
        float smoothness = 0.5f;
        AssetRef normal_map;
        float bump_scale = 1.0f;
    };
}
