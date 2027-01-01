#pragma once

#include <cstdint>

#include "Core/Hash64.h"

namespace SDEngine::Scene
{
    // 番号を変えると、同じ種の動きが変わる。足すときは終わりに足す。
    enum class ParticleRandomItem : uint32_t
    {
        StartLifetime = 0,
        StartSpeed = 1,
        StartSize = 2,
        StartRotation = 3,
        StartColor = 4,
        GravityModifier = 5,
        ColorOverLifetime = 6,
        SizeOverLifetime = 7,
        RotationOverLifetime = 8,
        Shape = 9,
        StartDelay = 10,
        RateOverTime = 11,
        BurstCount = 12,
        BurstProbability = 13,
        RateOverDistance = 14,
        TextureSheetFrame = 15,
        TextureSheetStartFrame = 16,
        VelocityOverLifetimeX = 17,
        VelocityOverLifetimeY = 18,
        VelocityOverLifetimeZ = 19,
        ForceOverLifetimeX = 20,
        ForceOverLifetimeY = 21,
        ForceOverLifetimeZ = 22,
        LimitVelocitySpeed = 23,
        LimitVelocityDrag = 24,
        NoiseStrength = 25,
        CollisionDampen = 26,
        CollisionBounce = 27,
        CollisionLifetimeLoss = 28,
        SubEmitterProbability = 29,
        RotationAxis = 30,
    };

    // 部品の種と通し番号から、粒の種を作る。
    [[nodiscard]] inline uint32_t MakeParticleSeed(uint32_t system_seed, uint32_t index) noexcept
    {
        // 足す数は、0 と 0 の結果が 0 にならないようにするため。
        const uint64_t source = ((static_cast<uint64_t>(system_seed) << 32) | index) + 0x9E3779B97F4A7C15ull;
        return static_cast<uint32_t>(Mix64(source) >> 32);
    }

    // 0 以上 1 未満。<random> の分布を使わないのは、処理系で結果が変わるため。
    [[nodiscard]] inline float MakeParticleRatio(uint32_t bits) noexcept
    {
        return static_cast<float>(bits >> 8) * 0x1p-24f;
    }

    // 0 以上 1 未満。同じ引数なら、いつも同じ値。
    [[nodiscard]] inline float GetParticleRatio(uint32_t seed, ParticleRandomItem item) noexcept
    {
        return MakeParticleRatio(MakeParticleSeed(seed, static_cast<uint32_t>(item)));
    }

    // 1 つの項目で、続けていくつも引くための乱数。出る形が使う。
    class ParticleRandom
    {
      public:
        ParticleRandom(uint32_t seed, ParticleRandomItem item) noexcept
            : state(MakeParticleSeed(seed, static_cast<uint32_t>(item)))
        {
        }

        // 0 以上 1 未満。
        [[nodiscard]] float NextFloat() noexcept
        {
            this->state += 0x9E3779B9u;
            return MakeParticleRatio(MakeParticleSeed(this->state, 0));
        }

      private:
        uint32_t state = 0;
    };
}
