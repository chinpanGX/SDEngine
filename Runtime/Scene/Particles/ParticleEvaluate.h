#pragma once

#include <cstdint>

#include "Core/MinMaxCurve.h"
#include "Scene/Particles/ParticleLimits.h"
#include "Scene/Particles/ParticleRandom.h"

namespace SDEngine::Scene
{
    // curve.min_max_state の代わりに、mode の決め方で引く。割合は、種と項目で決まる。
    [[nodiscard]] inline float EvaluateParticleCurve(const MinMaxCurve& curve, MinMaxCurveMode mode, float progress,
                                                     uint32_t seed, ParticleRandomItem item, const ParticleLimit& limit)
    {
        return LimitParticleValue(EvaluateMinMaxCurve(curve, mode, progress, GetParticleRatio(seed, item)), limit);
    }

    [[nodiscard]] inline float EvaluateParticleCurve(const MinMaxCurve& curve, float progress, uint32_t seed,
                                                     ParticleRandomItem item, const ParticleLimit& limit)
    {
        return EvaluateParticleCurve(curve, curve.min_max_state, progress, seed, item, limit);
    }
}
