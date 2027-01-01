#pragma once

#include <cstdint>
#include <initializer_list>
#include <span>
#include <vector>

#include <doctest/doctest.h>

#include "Scene/ParticleSceneTestHelpers.h"
#include "Scene/Particles/ParticleCollisionEvents.h"
#include "Scene/Particles/ParticleControl.h"
#include "Scene/Physics/PhysicsTestScene.h"

// 粒の当たりを、シーンの中で確かめるテストの準備。
namespace SDEngine::Tests
{
    inline constexpr Vector3 COLLISION_GRAVITY{0.0f, -9.81f, 0.0f};

    // 自分では粒を出さない、大きさ 0.2 の部品。World の空間で、重力 0。
    [[nodiscard]] inline Scene::ParticleSystem MakeCollisionSystem(Scene::ParticleCollisionType type)
    {
        Scene::ParticleSystem system = MakeSystem();
        system.rate_over_time = MakeConstant(0.0f);
        system.start_size = MakeConstant(0.2f);
        system.simulation_space = Scene::ParticleSimulationSpace::World;
        system.collision_enabled = true;
        system.collision_type = type;
        system.collision_send_messages = true;
        return system;
    }

    [[nodiscard]] inline Scene::Particle MakeCollisionParticle(const Vector3& position, const Vector3& velocity)
    {
        return {.position = position, .velocity = velocity, .lifetime = 5.0f, .start_size = 0.2f, .seed = 1};
    }

    struct CollisionScene : PhysicsTestScene
    {
        Scene::Entity AddSystem(const Scene::ParticleSystem& system, const Vector3& position = {},
                                const Quaternion& rotation = {}, const Vector3& scale = {1.0f, 1.0f, 1.0f})
        {
            const Scene::Entity entity = this->Create("Particles", position, rotation, scale);
            entity.Add(system);
            return entity;
        }

        Scene::Entity AddBlock(const Vector3& center, const Vector3& size, const Quaternion& rotation = {})
        {
            const Scene::Entity entity = this->Create("Block", center, rotation);
            entity.Add(Scene::BoxCollider{.size = size});
            return entity;
        }

        // 上の面が y = 0 の、広い床。
        Scene::Entity AddWideFloor()
        {
            return this->AddBlock({0.0f, -1.0f, 0.0f}, {100.0f, 2.0f, 100.0f});
        }

        // type に合う床を足して、system から使えるようにする。
        void AddFloorFor(Scene::ParticleSystem& system)
        {
            if (system.collision_type == Scene::ParticleCollisionType::World)
            {
                this->AddWideFloor();
                return;
            }
            system.collision_planes = {{this->Create("Plane", {}).GetGuid()}};
        }

        void Write(Scene::Entity entity, std::span<const Scene::Particle> particles)
        {
            Scene::ParticleControl(this->GetScene(), entity).SetParticles(particles);
        }

        void Write(Scene::Entity entity, std::initializer_list<Scene::Particle> particles)
        {
            this->Write(entity, std::span(particles.begin(), particles.size()));
        }

        [[nodiscard]] std::vector<Scene::Particle> Particles(Scene::Entity entity)
        {
            return CopyParticles(this->GetScene(), entity);
        }

        [[nodiscard]] Scene::Particle Only(Scene::Entity entity)
        {
            const std::vector<Scene::Particle> particles = this->Particles(entity);
            REQUIRE(particles.size() == 1);
            return particles.front();
        }

        [[nodiscard]] std::span<const Scene::ParticleCollisionEvent> Events()
        {
            return Scene::GetParticleCollisionEvents(this->GetScene());
        }
    };

    inline void CheckClose(const Vector3& value, const Vector3& expected, float tolerance)
    {
        CAPTURE(value.x);
        CAPTURE(value.y);
        CAPTURE(value.z);
        CAPTURE(expected.x);
        CAPTURE(expected.y);
        CAPTURE(expected.z);
        CHECK(IsNear(value, expected, tolerance));
    }
}
