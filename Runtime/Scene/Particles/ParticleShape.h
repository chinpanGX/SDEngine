#pragma once

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    class ParticleRandom;
    struct ParticleSystem;

    struct ParticleShapeSample
    {
        Vector3 position;
        // 長さ 1。
        Vector3 direction;
    };

    // エンティティから見た位置と向き。Shape がオフなら、0 と +Z。
    [[nodiscard]] ParticleShapeSample SampleParticleShape(const ParticleSystem& system, ParticleRandom& random);
}
