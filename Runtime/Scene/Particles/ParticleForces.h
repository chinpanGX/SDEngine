#pragma once

#include "Core/Math.h"
#include "Scene/Particles/ParticleSystem.h"

namespace SDEngine::Scene
{
    struct Particle;
    struct ParticleStep;

    // Velocity over Lifetime がオンで、X、Y、Z の決め方が違う。このとき、足す速度は 3 軸とも 0 になる。
    [[nodiscard]] bool HasMixedVelocityModes(const ParticleSystem& system) noexcept;

    // 次の 3 つは、刻みの初めの進み（progress）で曲線を引く。ヒープを確保しない。

    // 位置を変えるときだけ足す速度。粒の空間。部分がオフなら 0。
    [[nodiscard]] Vector3 GetVelocityOverLifetime(const ParticleSystem& system, const ParticleStep& step,
                                                  const Particle& particle, float progress);
    // 1 秒あたりに速度へ足す量。粒の空間。部分がオフなら 0。
    [[nodiscard]] Vector3 GetForceOverLifetime(const ParticleSystem& system, const ParticleStep& step,
                                               const Particle& particle, float progress);
    // velocity は、足す速度まで含めた速度。上限、抵抗の順に掛ける。部分がオフなら、そのまま返す。
    [[nodiscard]] Vector3 LimitParticleVelocity(const ParticleSystem& system, const Particle& particle, float progress,
                                                float seconds, const Vector3& velocity);
}
