#pragma once

#include <cstdint>

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    // 番号は、Unity のファイルの並べ方の番号と同じ。
    enum class ParticleSortMode : int32_t
    {
        None,
        ByDistance,
        OldestInFront,
        YoungestInFront,
    };

    // 粒の描き方の部品（データだけ）。
    // Particle System と同じエンティティに付ける。無ければ、粒は動くが描かれない。
    struct ParticleSystemRenderer
    {
        bool enabled = true;
        AssetRef material;
        ParticleSortMode sort_mode = ParticleSortMode::None;
        float min_particle_size = 0.0f;
        float max_particle_size = 0.5f;
    };
}
