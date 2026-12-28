#pragma once

#include <vector>

#include "Core/MinMaxCurve.h"
#include "Scene/Particles/ParticleSimulation.h"

namespace SDEngine::Tests
{
    [[nodiscard]] inline MinMaxCurve MakeConstant(float value)
    {
        return {.scalar = value};
    }

    [[nodiscard]] inline MinMaxCurve MakeTwoConstants(float min, float max)
    {
        return {.min_max_state = MinMaxCurveMode::TwoConstants, .scalar = max, .min_scalar = min};
    }

    // 0 から 1 への直線に、倍率を掛ける。
    [[nodiscard]] inline MinMaxCurve MakeLine(float scalar)
    {
        return {.min_max_state = MinMaxCurveMode::Curve,
                .scalar = scalar,
                .max_curve = {.keys = {{.time = 0.0f, .value = 0.0f, .in_slope = 1.0f, .out_slope = 1.0f},
                                       {.time = 1.0f, .value = 1.0f, .in_slope = 1.0f, .out_slope = 1.0f}}}};
    }

    [[nodiscard]] inline Scene::ParticleBurst MakeBurst(float time, float count)
    {
        return {.time = time, .count = MakeConstant(count)};
    }

    // 出した粒を全部ためる。
    struct EmissionRun
    {
        Scene::ParticleSystem system;
        Scene::ParticleEmission emission;
        std::vector<Scene::ParticleSpawn> spawns;

        void Start(uint32_t seed = 1)
        {
            this->spawns.clear();
            this->emission.Start(this->system, seed);
        }

        // これまでに出した数を返す。
        size_t Advance(float delta_seconds, int count = 1)
        {
            for (int i = 0; i < count; ++i)
            {
                this->emission.Advance(this->system, delta_seconds, [this](const Scene::ParticleSpawn& spawn) {
                    this->spawns.push_back(spawn);
                    return true;
                });
            }
            return this->spawns.size();
        }

        // エンティティが moved_distance だけ動いた更新を 1 回行い、この回に出した粒を返す。
        std::vector<Scene::ParticleSpawn> AdvanceMoved(float delta_seconds, float moved_distance)
        {
            std::vector<Scene::ParticleSpawn> added;
            const std::function<bool(const Scene::ParticleSpawn&)> sink = [&added](const Scene::ParticleSpawn& spawn) {
                added.push_back(spawn);
                return true;
            };
            this->emission.Advance(this->system, delta_seconds, sink, moved_distance);
            this->spawns.insert(this->spawns.end(), added.begin(), added.end());
            return added;
        }
    };

    struct SimulationRun
    {
        Scene::ParticleSystem system;
        Scene::ParticleSimulation simulation;
        Scene::ParticleStep step;

        void Start(uint32_t seed = 1)
        {
            this->simulation.Start(this->system, seed, this->step);
        }

        // 今の粒の数を返す。
        size_t Advance(float delta_seconds, int count = 1)
        {
            this->step.delta_seconds = delta_seconds;
            for (int i = 0; i < count; ++i)
            {
                this->simulation.Advance(this->system, this->step);
            }
            return this->simulation.GetParticles().size();
        }

        size_t Emit(uint32_t count)
        {
            this->simulation.Emit(this->system, count, this->step);
            return this->simulation.GetParticles().size();
        }

        [[nodiscard]] std::vector<Scene::Particle> CopyParticles() const
        {
            const auto particles = this->simulation.GetParticles();
            return {particles.begin(), particles.end()};
        }
    };
}
