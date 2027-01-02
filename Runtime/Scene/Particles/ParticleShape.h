#pragma once

#include <cstdint>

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

    // 形の中の点に、形の拡大、回転、位置を掛ける。結果は、エンティティから見た位置。
    [[nodiscard]] Vector3 TransformParticleShapePoint(const ParticleSystem& system, const Vector3& point);

    // エンティティから見た位置と向き。Shape がオフなら、0 と +Z。
    [[nodiscard]] ParticleShapeSample SampleParticleShape(const ParticleSystem& system, ParticleRandom& random);

    // Mesh の粒を回す軸。部品から見た向きで、長さ 1。direction は SampleParticleShape が返した向き。
    // seed は粒の種で、Box だけが使う。
    [[nodiscard]] Vector3 GetParticleRotationAxis(const ParticleSystem& system, const Vector3& direction,
                                                  uint32_t seed);
}
