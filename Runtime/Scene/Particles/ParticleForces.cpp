#include "pch.h"
#include "Scene/Particles/ParticleForces.h"

#include "Scene/Particles/ParticleEvaluate.h"
#include "Scene/Particles/ParticleSimulation.h"

namespace SDEngine::Scene
{
    namespace
    {
        // Dampen は、1/30 秒に減らす割合。
        constexpr float DAMPEN_RATE = 30.0f;

        [[nodiscard]] Vector3 ToParticleSpace(const ParticleStep& step, ParticleSimulationSpace space,
                                              const Float3& value)
        {
            return ToVector3(TransformPoint(value, space == ParticleSimulationSpace::World
                                                       ? step.world_value_to_particle
                                                       : step.local_value_to_particle));
        }
    }

    bool HasMixedVelocityModes(const ParticleSystem& system) noexcept
    {
        const MinMaxCurveMode mode = system.velocity_over_lifetime_x.min_max_state;
        return system.velocity_over_lifetime_enabled && (system.velocity_over_lifetime_y.min_max_state != mode ||
                                                         system.velocity_over_lifetime_z.min_max_state != mode);
    }

    Vector3 GetVelocityOverLifetime(const ParticleSystem& system, const ParticleStep& step, const Particle& particle,
                                    float progress)
    {
        if (!system.velocity_over_lifetime_enabled || HasMixedVelocityModes(system))
        {
            return {};
        }
        const auto evaluate = [&](const MinMaxCurve& curve, ParticleRandomItem item) {
            return EvaluateParticleCurve(curve, progress, particle.seed, item, PARTICLE_VELOCITY_OVER_LIFETIME);
        };
        return ToParticleSpace(step, system.velocity_over_lifetime_space,
                               {evaluate(system.velocity_over_lifetime_x, ParticleRandomItem::VelocityOverLifetimeX),
                                evaluate(system.velocity_over_lifetime_y, ParticleRandomItem::VelocityOverLifetimeY),
                                evaluate(system.velocity_over_lifetime_z, ParticleRandomItem::VelocityOverLifetimeZ)});
    }

    Vector3 GetForceOverLifetime(const ParticleSystem& system, const ParticleStep& step, const Particle& particle,
                                 float progress)
    {
        if (!system.force_over_lifetime_enabled)
        {
            return {};
        }
        // 年齢は更新のたびに変わるので、種に混ぜると更新ごとに引き直せて、同じ種なら同じ動きになる。
        const uint32_t seed = system.force_over_lifetime_randomized
                                  ? MakeParticleSeed(particle.seed, std::bit_cast<uint32_t>(particle.age))
                                  : particle.seed;
        const MinMaxCurveMode mode = system.force_over_lifetime_x.min_max_state;
        const auto evaluate = [&](const MinMaxCurve& curve, ParticleRandomItem item) {
            return EvaluateParticleCurve(curve, mode, progress, seed, item, PARTICLE_FORCE_OVER_LIFETIME);
        };
        return ToParticleSpace(step, system.force_over_lifetime_space,
                               {evaluate(system.force_over_lifetime_x, ParticleRandomItem::ForceOverLifetimeX),
                                evaluate(system.force_over_lifetime_y, ParticleRandomItem::ForceOverLifetimeY),
                                evaluate(system.force_over_lifetime_z, ParticleRandomItem::ForceOverLifetimeZ)});
    }

    Vector3 LimitParticleVelocity(const ParticleSystem& system, const Particle& particle, float progress, float seconds,
                                  const Vector3& velocity)
    {
        if (!system.limit_velocity_over_lifetime_enabled)
        {
            return velocity;
        }
        const float old_speed = Length({velocity.x, velocity.y, velocity.z});
        // 0 では割れない。極端な値で長さが無限大になったときも、割ると NaN になる。
        if (old_speed <= 0.0f || !std::isfinite(old_speed))
        {
            return velocity;
        }

        float speed = old_speed;
        const float limit =
            EvaluateParticleCurve(system.limit_velocity_speed, progress, particle.seed,
                                  ParticleRandomItem::LimitVelocitySpeed, PARTICLE_LIMIT_VELOCITY_SPEED);
        if (speed > limit)
        {
            const float dampen = LimitParticleValue(system.limit_velocity_dampen, PARTICLE_LIMIT_VELOCITY_DAMPEN);
            speed = limit + (speed - limit) * std::pow(1.0f - dampen, DAMPEN_RATE * seconds);
        }

        float drag = EvaluateParticleCurve(system.limit_velocity_drag, progress, particle.seed,
                                           ParticleRandomItem::LimitVelocityDrag, PARTICLE_LIMIT_VELOCITY_DRAG);
        if (system.limit_velocity_multiply_drag_by_size)
        {
            const float radius = GetParticleSize(system, particle) * 0.5f;
            drag *= DirectX::XM_PI * radius * radius;
        }
        if (system.limit_velocity_multiply_drag_by_velocity)
        {
            drag *= speed * speed;
        }
        speed = std::max(speed - drag * seconds, 0.0f);

        const float ratio = speed / old_speed;
        return {velocity.x * ratio, velocity.y * ratio, velocity.z * ratio};
    }
}
