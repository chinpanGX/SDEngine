#pragma once

#include <cstdint>

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    struct Particle;
    struct ParticleSystem;

    // 位置を変えるときだけ足す速度。粒の空間。部分がオフなら 0。
    // particle.position は、刻みの初めの位置。progress は、刻みの初めの寿命の進み。
    [[nodiscard]] Vector3 GetNoiseVelocity(const ParticleSystem& system, uint32_t system_seed, const Particle& particle,
                                           float progress);
}
