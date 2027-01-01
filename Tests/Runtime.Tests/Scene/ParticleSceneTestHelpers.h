#pragma once

#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "Common/TestGuid.h"
#include "Core/Log.h"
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

    // 生きているあいだの、区分 Particles の警告の数を数える。
    class ParticleCategoryWarningCounter
    {
      public:
        ParticleCategoryWarningCounter()
        {
            this->handle = SDEngine::AddLogSink([this](const SDEngine::LogEntry& entry) {
                if (entry.category == "Particles" && entry.level == SDEngine::LogLevel::Warning)
                {
                    ++this->count;
                }
            });
        }

        ~ParticleCategoryWarningCounter()
        {
            SDEngine::RemoveLogSink(this->handle);
        }

        ParticleCategoryWarningCounter(const ParticleCategoryWarningCounter&) = delete;
        ParticleCategoryWarningCounter& operator=(const ParticleCategoryWarningCounter&) = delete;

        int count = 0;

      private:
        SDEngine::LogSinkHandle handle{};
    };

    // スクリプトが書く粒の、もとにする値。寿命の残りは 4 秒。
    [[nodiscard]] inline Scene::Particle MakeValidParticle()
    {
        return {.position = {1.0f, 2.0f, 3.0f},
                .velocity = {1.0f, 0.0f, 0.0f},
                .age = 1.0f,
                .lifetime = 5.0f,
                .start_size = 1.0f,
                .rotation = 0.0f,
                .start_color = {1.0f, 1.0f, 1.0f, 1.0f},
                .seed = 1};
    }

    // MakeValidParticle の 1 つか 2 つの項目を、有限でない値に変えた粒。
    struct InvalidParticleCase
    {
        std::string name;
        Scene::Particle particle;
        // 正しい粒 2 つと合わせて 3 つ書いた直後の数。
        size_t count = 3;
        // 6 秒後の数。正しい粒は、4 秒で消える。
        size_t count_after_300_frames = 0;
        // 書いた直後に読める age。
        float written_age = 1.0f;
        // 1 フレーム進めたあとに、描く一覧に入る。
        bool is_drawn = false;
    };

    [[nodiscard]] inline std::vector<InvalidParticleCase> MakeInvalidParticleCases()
    {
        constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
        constexpr float POSITIVE_INFINITY = std::numeric_limits<float>::infinity();
        using Field = float& (*)(Scene::Particle&);
        const std::pair<const char*, Field> fields[] = {
            {"position.x", [](Scene::Particle& particle) -> float& { return particle.position.x; }},
            {"position.y", [](Scene::Particle& particle) -> float& { return particle.position.y; }},
            {"position.z", [](Scene::Particle& particle) -> float& { return particle.position.z; }},
            {"velocity.x", [](Scene::Particle& particle) -> float& { return particle.velocity.x; }},
            {"velocity.y", [](Scene::Particle& particle) -> float& { return particle.velocity.y; }},
            {"velocity.z", [](Scene::Particle& particle) -> float& { return particle.velocity.z; }},
            {"start_size", [](Scene::Particle& particle) -> float& { return particle.start_size; }},
            {"rotation", [](Scene::Particle& particle) -> float& { return particle.rotation; }},
            {"start_color.r", [](Scene::Particle& particle) -> float& { return particle.start_color.r; }},
            {"start_color.g", [](Scene::Particle& particle) -> float& { return particle.start_color.g; }},
            {"start_color.b", [](Scene::Particle& particle) -> float& { return particle.start_color.b; }},
            {"start_color.a", [](Scene::Particle& particle) -> float& { return particle.start_color.a; }},
        };
        const std::pair<const char*, float> values[] = {
            {"NaN", NOT_A_NUMBER}, {"+inf", POSITIVE_INFINITY}, {"-inf", -POSITIVE_INFINITY}};
        std::vector<InvalidParticleCase> cases;
        for (const auto& [field_name, field] : fields)
        {
            for (const auto& [value_name, value] : values)
            {
                InvalidParticleCase item{.name = std::string(field_name) + " = " + value_name,
                                         .particle = MakeValidParticle()};
                field(item.particle) = value;
                cases.push_back(item);
            }
        }
        const auto add = [&cases](const char* name, float age, float lifetime, size_t count, size_t remaining,
                                  float written_age, bool is_drawn) {
            InvalidParticleCase item{.name = name,
                                     .particle = MakeValidParticle(),
                                     .count = count,
                                     .count_after_300_frames = remaining,
                                     .written_age = written_age,
                                     .is_drawn = is_drawn};
            item.particle.age = age;
            item.particle.lifetime = lifetime;
            cases.push_back(item);
        };
        add("age = NaN", NOT_A_NUMBER, 5.0f, 3, 1, NOT_A_NUMBER, false);
        add("age = +inf", POSITIVE_INFINITY, 5.0f, 2, 0, POSITIVE_INFINITY, false);
        add("lifetime = NaN", 1.0f, NOT_A_NUMBER, 3, 1, 1.0f, false);
        add("lifetime = +inf", 1.0f, POSITIVE_INFINITY, 3, 1, 1.0f, true);
        add("lifetime = -inf", 1.0f, -POSITIVE_INFINITY, 2, 0, 1.0f, false);
        add("age = NaN, lifetime = +inf", NOT_A_NUMBER, POSITIVE_INFINITY, 3, 1, 0.0f, true);
        add("age = NaN, lifetime = -1", NOT_A_NUMBER, -1.0f, 3, 1, NOT_A_NUMBER, false);
        return cases;
    }

    // NaN どうし、同じ符号の無限大どうしも、同じ値とみなす。
    [[nodiscard]] inline bool IsSameValue(float value, float expected, float tolerance)
    {
        if (std::isnan(value) || std::isnan(expected))
        {
            return std::isnan(value) && std::isnan(expected);
        }
        if (std::isinf(value) || std::isinf(expected))
        {
            return value == expected;
        }
        return std::abs(value - expected) <= tolerance;
    }

    [[nodiscard]] inline bool IsSameParticle(const Scene::Particle& value, const Scene::Particle& expected,
                                             float tolerance)
    {
        return IsSameValue(value.position.x, expected.position.x, tolerance) &&
               IsSameValue(value.position.y, expected.position.y, tolerance) &&
               IsSameValue(value.position.z, expected.position.z, tolerance) &&
               IsSameValue(value.velocity.x, expected.velocity.x, tolerance) &&
               IsSameValue(value.velocity.y, expected.velocity.y, tolerance) &&
               IsSameValue(value.velocity.z, expected.velocity.z, tolerance) &&
               IsSameValue(value.age, expected.age, tolerance) &&
               IsSameValue(value.lifetime, expected.lifetime, tolerance) &&
               IsSameValue(value.start_size, expected.start_size, tolerance) &&
               IsSameValue(value.rotation, expected.rotation, tolerance) &&
               IsSameValue(value.start_color.r, expected.start_color.r, tolerance) &&
               IsSameValue(value.start_color.g, expected.start_color.g, tolerance) &&
               IsSameValue(value.start_color.b, expected.start_color.b, tolerance) &&
               IsSameValue(value.start_color.a, expected.start_color.a, tolerance) && value.seed == expected.seed;
    }
}
