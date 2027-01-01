#include "pch.h"
#include "Scene/Particles/ParticleNoise.h"

#include "Core/GradientNoise.h"
#include "Scene/Particles/ParticleEvaluate.h"
#include "Scene/Particles/ParticleSimulation.h"

namespace SDEngine::Scene
{
    namespace
    {
        // Strength が 1 のときの 1 軸の二乗平均の平方根を、Unity で測った 1.2532 に合わせる係数。
        constexpr float NOISE_SPEED = 1.2583f;
    }

    Vector3 GetNoiseVelocity(const ParticleSystem& system, uint32_t system_seed, const Particle& particle,
                             float progress)
    {
        if (!system.noise_enabled)
        {
            return {};
        }
        const float strength = EvaluateParticleCurve(system.noise_strength, progress, particle.seed,
                                                     ParticleRandomItem::NoiseStrength, PARTICLE_NOISE_STRENGTH);
        // 型情報の範囲は Inspector の入力だけを止める。ファイルの範囲の外の値は、ここまで届く。
        const float frequency = LimitParticleValue(system.noise_frequency, PARTICLE_NOISE_FREQUENCY);
        const Vector3 noise = EvaluateCurlNoise(
            {particle.position.x * frequency, particle.position.y * frequency, particle.position.z * frequency},
            system_seed, LimitNoiseOctaves(system.noise_octaves));
        const float speed = strength * NOISE_SPEED * (system.noise_damping ? 1.0f : frequency);
        return {noise.x * speed, noise.y * speed, noise.z * speed};
    }
}
