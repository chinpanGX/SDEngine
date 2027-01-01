#include "pch.h"
#include "Scene/Particles/ParticleLimits.h"

namespace SDEngine::Scene
{
    float LimitParticleValue(float value, const ParticleLimit& limit) noexcept
    {
        if (!std::isfinite(value))
        {
            return limit.default_value;
        }
        return std::clamp(value, limit.min, limit.max);
    }

    int32_t LimitParticleCount(int32_t value) noexcept
    {
        return std::max(value, 0);
    }

    int32_t LimitTextureSheetTiles(int32_t value) noexcept
    {
        return std::clamp(value, 1, MAX_TEXTURE_SHEET_TILES);
    }

    int32_t LimitNoiseOctaves(int32_t value) noexcept
    {
        return std::clamp(value, 1, MAX_NOISE_OCTAVES);
    }
}
