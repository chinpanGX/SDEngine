#pragma once

#include <array>
#include <optional>
#include <vector>

#include <doctest/doctest.h>

#include "Common/TestGuid.h"
#include "Core/TaskScheduler.h"
#include "Scene/EntityInfo.h"
#include "Scene/ParticleTestHelpers.h"
#include "Scene/Particles/ParticleScene.h"
#include "Scene/Particles/ParticleSystem.h"
#include "Scene/PlayController.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"
#include "Scene/Transform.h"

// シーンの中で、Particle System を再生するテストの準備。ランタイムと同じ SystemRunner で回す。
namespace SDEngine::Tests
{
    inline constexpr float PARTICLE_FRAME_SECONDS = 0.02f;
    inline constexpr int FRAMES_PER_SECOND = 50;
    inline constexpr Scene::FrameAdvance PARTICLE_PLAYING{.run_play_only = true};

    [[nodiscard]] inline Scene::ParticleSystem MakeSystem()
    {
        Scene::ParticleSystem system;
        system.start_lifetime = MakeConstant(5.0f);
        system.start_speed = MakeConstant(0.0f);
        system.gravity_modifier = MakeConstant(0.0f);
        system.scaling_mode = Scene::ParticleScalingMode::Local;
        system.auto_random_seed = false;
        system.random_seed = 1;
        system.rate_over_time = MakeConstant(10.0f);
        system.rate_over_distance = MakeConstant(0.0f);
        system.shape_enabled = false;
        return system;
    }

    [[nodiscard]] inline bool IsActive(Scene::Entity entity)
    {
        return !entity.Has<Scene::EntityInfo>() || entity.Read<Scene::EntityInfo>().is_active;
    }

    inline void SetActive(Scene::Entity entity, bool is_active)
    {
        if (entity.Has<Scene::EntityInfo>())
        {
            entity.Get<Scene::EntityInfo>().is_active = is_active;
            return;
        }
        entity.Add(Scene::EntityInfo{.is_active = is_active});
    }

    [[nodiscard]] inline Scene::ParticleInstance* FindRow(Scene::Scene& scene, Scene::Entity entity)
    {
        Scene::ParticleScene* const particles = scene.GetParticleScene();
        return particles == nullptr ? nullptr : particles->Find(static_cast<entt::entity>(entity.GetPickId() - 1u));
    }

    [[nodiscard]] inline std::vector<Scene::Particle> CopyParticles(Scene::Scene& scene, Scene::Entity entity)
    {
        const Scene::ParticleInstance* const row = FindRow(scene, entity);
        if (row == nullptr)
        {
            return {};
        }
        const auto particles = row->simulation.GetParticles();
        return {particles.begin(), particles.end()};
    }

    struct ParticleFixture
    {
        ParticleFixture()
        {
            const auto transform = Scene::SystemRegistry::Get().Find("TransformSystem");
            const auto particles = Scene::SystemRegistry::Get().Find("ParticleSystemSystem");
            REQUIRE(transform.has_value());
            REQUIRE(particles.has_value());
            CHECK(particles->get().run_mode == Scene::SystemRunMode::PlayingOnly);
            const std::array<Scene::SystemDesc, 2> table = {transform->get(), particles->get()};
            const auto schedule = Scene::BuildSchedule(table);
            REQUIRE(schedule.has_value());
            this->runner.emplace(*schedule);
        }

        Scene::Entity Add(uint32_t id, const Scene::ParticleSystem& system, const Scene::Transform& transform = {})
        {
            Scene::Entity entity = *this->scene.CreateEntity(TestGuid(id));
            entity.Add(transform);
            entity.Add(system);
            return entity;
        }

        void Run(float seconds = PARTICLE_FRAME_SECONDS, Scene::FrameAdvance advance = PARTICLE_PLAYING)
        {
            this->scheduler.BeginFrame();
            this->runner->Run(this->scene, advance, seconds);
            this->scene.FlushEntityCommands({});
        }

        void RunFrames(int count, Scene::FrameAdvance advance = PARTICLE_PLAYING)
        {
            for (int i = 0; i < count; ++i)
            {
                this->Run(PARTICLE_FRAME_SECONDS, advance);
            }
        }

        [[nodiscard]] Scene::ParticleInstance* Row(Scene::Entity entity)
        {
            return FindRow(this->scene, entity);
        }

        [[nodiscard]] std::vector<Scene::Particle> Particles(Scene::Entity entity)
        {
            return CopyParticles(this->scene, entity);
        }

        [[nodiscard]] size_t Count(Scene::Entity entity)
        {
            return this->Particles(entity).size();
        }

        TaskScheduler scheduler;
        std::optional<Scene::SystemRunner> runner;
        Scene::Scene scene;
    };
}
