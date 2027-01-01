#include <algorithm>
#include <chrono>
#include <vector>

#include <doctest/doctest.h>

#include "Scene/ParticleCollisionTestHelpers.h"
#include "Scene/Particles/ParticleSystemSystem.h"

namespace
{
    using SDEngine::Quaternion;
    using SDEngine::Vector3;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::Particle;
    using SDEngine::Scene::ParticleCollisionEvent;
    using SDEngine::Scene::ParticleCollisionType;
    using SDEngine::Scene::ParticleSystem;
    using SDEngine::Tests::AxisAngle;
    using SDEngine::Tests::CheckClose;
    using SDEngine::Tests::CollisionScene;
    using SDEngine::Tests::IsNear;
    using SDEngine::Tests::MakeCollisionParticle;
    using SDEngine::Tests::MakeCollisionSystem;
    using SDEngine::Tests::MakeConstant;

    constexpr float STEP_SECONDS = 0.02f;

    // 寿命のあいだに、大きさが 0 から 1 になる部品。
    [[nodiscard]] ParticleSystem MakeGrowingSystem(float lifetime_loss)
    {
        ParticleSystem system = MakeCollisionSystem(ParticleCollisionType::World);
        system.size_over_lifetime_enabled = true;
        system.gravity_modifier = MakeConstant(1.0f);
        system.collision_bounce = MakeConstant(0.0f);
        system.collision_lifetime_loss = MakeConstant(lifetime_loss);
        return system;
    }

    [[nodiscard]] Particle MakeGrowingParticle(const Vector3& position, const Vector3& velocity)
    {
        Particle particle = MakeCollisionParticle(position, velocity);
        particle.start_size = 1.0f;
        return particle;
    }
}

TEST_CASE("ParticleWorldCollision: a box stops particles")
{
    CollisionScene test;
    test.AddBlock({}, {2.0f, 2.0f, 2.0f});
    ParticleSystem system = MakeCollisionSystem(ParticleCollisionType::World);
    system.gravity_modifier = MakeConstant(1.0f);
    system.collision_bounce = MakeConstant(0.5f);
    const Entity entity = test.AddSystem(system);
    test.Step();
    std::vector<Particle> particles;
    for (uint32_t i = 0; i < 100; ++i)
    {
        particles.push_back(MakeCollisionParticle(
            {-0.9f + 0.2f * static_cast<float>(i % 10), 4.0f, -0.9f + 0.2f * static_cast<float>(i / 10)}, {}));
        particles.back().lifetime = 100.0f;
    }
    test.Write(entity, particles);
    for (uint32_t step = 0; step < 250; ++step)
    {
        test.Step();
        CAPTURE(step);
        const std::vector<Particle> moved = test.Particles(entity);
        REQUIRE(moved.size() == 100);
        REQUIRE(std::ranges::all_of(moved, [](const Particle& particle) { return particle.position.y > 1.0f; }));
    }
}

TEST_CASE("ParticleWorldCollision: a fast particle")
{
    CollisionScene test;
    test.AddBlock({}, {10.0f, 0.01f, 10.0f});
    const Entity entity = test.AddSystem(MakeCollisionSystem(ParticleCollisionType::World));
    test.Step();
    test.Write(entity, {MakeCollisionParticle({0.0f, 5.0f, 0.0f}, {0.0f, -1000.0f, 0.0f})});
    test.Step();
    CHECK(IsNear(test.Only(entity).position.y, 15.21f, 0.03f));
    CheckClose(test.Only(entity).velocity, {0.0f, 1000.0f, 0.0f}, 1.0f);
}

TEST_CASE("ParticleWorldCollision: a growing particle")
{
    struct GrowingCase
    {
        Vector3 position;
        Vector3 velocity;
        float lifetime_loss;
        float seconds;
        uint32_t steps;
        // 半径のうち、床より上にある割合の下限。
        float ratio;
    };
    constexpr float SHORT_STEP = 1.0f / 144.0f;
    const GrowingCase cases[] = {{{0.0f, 0.5f, 0.0f}, {}, 0.0f, STEP_SECONDS, 200, 1.0f},
                                 {{0.0f, 0.5f, 0.0f}, {}, 0.0f, SHORT_STEP, 576, 1.0f},
                                 {{0.0f, 0.5f, 0.0f}, {3.0f, 0.0f, 0.0f}, 0.0f, SHORT_STEP, 576, 0.5f},
                                 {{0.0f, 0.49f, 0.0f}, {}, 0.3f, STEP_SECONDS, 17, 1.0f}};
    struct LossStep
    {
        uint32_t step;
        float age;
        float y;
    };
    constexpr LossStep LOSS_STEPS[] = {{15, 1.80f, 0.183f}, {16, 3.32f, 0.335f}, {17, 4.84f, 0.487f}};
    for (const GrowingCase& item : cases)
    {
        CAPTURE(item.velocity.x);
        CAPTURE(item.lifetime_loss);
        CAPTURE(item.seconds);
        CollisionScene test;
        test.AddWideFloor();
        const ParticleSystem system = MakeGrowingSystem(item.lifetime_loss);
        const Entity entity = test.AddSystem(system);
        test.Step();
        test.Write(entity, {MakeGrowingParticle(item.position, item.velocity)});
        for (uint32_t step = 1; step <= item.steps; ++step)
        {
            CAPTURE(step);
            test.RunFrame(item.seconds);
            const Particle particle = test.Only(entity);
            const float radius = GetParticleSize(system, particle) * 0.5f;
            REQUIRE(particle.position.y >= radius * item.ratio - 0.005f);
            for (const LossStep& expected : LOSS_STEPS)
            {
                if (item.lifetime_loss > 0.0f && expected.step == step)
                {
                    CHECK(IsNear(particle.age, expected.age, 0.001f));
                    CHECK(IsNear(particle.position.y, expected.y, 0.01f));
                }
            }
        }
    }
}

TEST_CASE("ParticleWorldCollision: a lifetime loss under a ceiling")
{
    CollisionScene test;
    test.AddWideFloor();
    test.AddBlock({0.0f, 1.15f, 0.0f}, {100.0f, 2.0f, 100.0f});
    const Entity entity = test.AddSystem(MakeGrowingSystem(0.3f));
    test.Step();
    Particle particle = MakeGrowingParticle({0.0f, 0.1f, 0.0f}, {0.0f, -5.0f, 0.0f});
    particle.age = 0.28f;
    test.Write(entity, {particle});
    test.Step();
    CHECK(IsNear(test.Only(entity).age, 1.8f, 0.001f));
    CHECK(IsNear(test.Only(entity).position.y, 0.119f, 0.005f));
    CHECK(IsNear(test.Only(entity).velocity.y, 0.0f, 0.0001f));
}

TEST_CASE("ParticleWorldCollision: a corner")
{
    CollisionScene test;
    test.AddBlock({0.0f, -1.0f, 0.0f}, {10.0f, 2.0f, 10.0f});
    test.AddBlock({2.0f, 4.0f, 0.0f}, {2.0f, 10.0f, 10.0f});
    const Entity entity = test.AddSystem(MakeCollisionSystem(ParticleCollisionType::World));
    test.Step();
    test.Write(entity, {MakeCollisionParticle({0.6f, 0.15f, 0.0f}, {30.0f, -20.0f, 0.0f})});
    test.Step();
    CheckClose(test.Only(entity).position, {0.899f, 0.251f, 0.0f}, 0.01f);
    CheckClose(test.Only(entity).velocity, {30.0f, 20.0f, 0.0f}, 0.1f);
    for (uint32_t step = 2; step <= 50; ++step)
    {
        CAPTURE(step);
        test.Step();
        const Particle moved = test.Only(entity);
        CHECK(moved.position.x <= 0.905f);
        CHECK(moved.position.y >= 0.095f);
        CHECK((step != 2 || moved.velocity.x < 0.0f));
    }
}

TEST_CASE("ParticleWorldCollision: layers and triggers")
{
    struct LayerCase
    {
        int32_t layer;
        bool is_trigger;
        uint32_t mask;
        float y;
        float speed;
    };
    const LayerCase cases[] = {{8, false, ~(1u << 8), 0.05f, -5.0f},
                               {8, false, ~0u, 0.151f, 5.0f},
                               {0, true, ~0u, 0.05f, -5.0f},
                               {2, false, ~0u, 0.151f, 5.0f}};
    for (const LayerCase& item : cases)
    {
        CAPTURE(item.layer);
        CAPTURE(item.is_trigger);
        CAPTURE(item.mask);
        CollisionScene test;
        const Entity block = test.AddBlock({0.0f, -1.0f, 0.0f}, {10.0f, 2.0f, 10.0f});
        block.Get<SDEngine::Scene::EntityInfo>().layer = item.layer;
        block.Get<SDEngine::Scene::BoxCollider>().is_trigger = item.is_trigger;
        ParticleSystem system = MakeCollisionSystem(ParticleCollisionType::World);
        system.collision_collides_with.bits = item.mask;
        const Entity entity = test.AddSystem(system);
        test.Step();
        test.Write(entity, {MakeCollisionParticle({0.0f, 0.15f, 0.0f}, {0.0f, -5.0f, 0.0f})});
        test.Step();
        CHECK(IsNear(test.Only(entity).position.y, item.y, 0.005f));
        CHECK(IsNear(test.Only(entity).velocity.y, item.speed, 0.0001f));
    }
}

TEST_CASE("ParticleWorldCollision: local space")
{
    struct LocalCase
    {
        Quaternion rotation;
        Vector3 scale;
        Vector3 box_center;
        Quaternion box_rotation;
        Particle particle;
        Vector3 position;
        Vector3 velocity;
        Vector3 event_point;
        Vector3 event_normal;
        Vector3 event_velocity;
    };
    const LocalCase cases[] = {{AxisAngle({0.0f, 1.0f, 0.0f}, 90.0f),
                                {2.0f, 2.0f, 2.0f},
                                {0.0f, -1.0f, 0.0f},
                                {},
                                MakeCollisionParticle({0.0f, 0.075f, 0.0f}, {0.0f, -2.0f, 1.5f}),
                                {0.0f, 0.0655f, 0.03f},
                                {0.0f, 2.0f, 1.5f},
                                {0.0375f, 0.1f, 0.0f},
                                {0.0f, 1.0f, 0.0f},
                                {3.0f, -4.0f, 0.0f}},
                               {{},
                                {4.0f, 3.0f, 2.0f},
                                {0.70711f, -0.70711f, 0.0f},
                                AxisAngle({0.0f, 0.0f, 1.0f}, 45.0f),
                                MakeCollisionParticle({-0.02652f, 0.03536f, 0.0f}, {0.88388f, -1.17851f, 0.0f}),
                                {-0.02669f, 0.03559f, 0.0f},
                                {-0.88388f, 1.17851f, 0.0f},
                                {-0.07071f, 0.07071f, 0.0f},
                                {-0.70711f, 0.70711f, 0.0f},
                                {3.53553f, -3.53553f, 0.0f}}};
    for (const LocalCase& item : cases)
    {
        CAPTURE(item.scale.x);
        CollisionScene test;
        test.AddBlock(item.box_center, {2.0f, 2.0f, 2.0f}, item.box_rotation);
        ParticleSystem system = MakeCollisionSystem(ParticleCollisionType::World);
        system.simulation_space = SDEngine::Scene::ParticleSimulationSpace::Local;
        const Entity entity = test.AddSystem(system, {}, item.rotation, item.scale);
        test.Step();
        test.Write(entity, {item.particle});
        test.Step();
        CheckClose(test.Only(entity).position, item.position, 0.005f);
        CheckClose(test.Only(entity).velocity, item.velocity, 0.02f);
        REQUIRE(test.Events().size() == 1);
        const ParticleCollisionEvent event = test.Events().front();
        CheckClose(event.point, item.event_point, 0.005f);
        CheckClose(event.normal, item.event_normal, 0.02f);
        CheckClose(event.velocity, item.event_velocity, 0.02f);
    }
}

TEST_CASE("ParticleWorldCollision: events")
{
    for (const ParticleCollisionType type : {ParticleCollisionType::Planes, ParticleCollisionType::World})
    {
        for (const bool sends_messages : {true, false})
        {
            CAPTURE(static_cast<int32_t>(type));
            CAPTURE(sends_messages);
            const bool is_world = type == ParticleCollisionType::World;
            CollisionScene test;
            const Entity body = test.Create("Body", {});
            Entity collider = body;
            ParticleSystem system = MakeCollisionSystem(type);
            system.collision_send_messages = sends_messages;
            if (is_world)
            {
                body.Add(SDEngine::Scene::Rigidbody{.is_kinematic = true});
                collider = test.CreateChild(body, "Box", {0.0f, -1.0f, 0.0f});
                collider.Add(SDEngine::Scene::BoxCollider{.size = {2.0f, 2.0f, 2.0f}});
            }
            else
            {
                system.collision_planes = {{body.GetGuid()}};
            }
            const Entity entity = test.AddSystem(system);
            test.Step();
            test.Write(entity, {MakeCollisionParticle({0.0f, 0.15f, 0.0f}, {3.0f, -4.0f, 0.0f})});
            test.Step();
            CHECK(test.Only(entity).velocity.y > 0.0f);
            if (sends_messages)
            {
                REQUIRE(test.Events().size() == 1);
                const ParticleCollisionEvent event = test.Events().front();
                const float tolerance = is_world ? 0.005f : 0.0001f;
                CHECK(event.particle_system == entity.GetGuid());
                CHECK(event.entity == body.GetGuid());
                CHECK(event.collider == collider.GetGuid());
                CheckClose(event.point, {0.0375f, 0.1f, 0.0f}, tolerance);
                CheckClose(event.normal, {0.0f, 1.0f, 0.0f}, tolerance);
                CheckClose(event.velocity, {3.0f, -4.0f, 0.0f}, tolerance);
            }
            else
            {
                CHECK(test.Events().empty());
            }
            test.Step();
            CHECK(test.Events().empty());
        }
    }
}

TEST_CASE("ParticleWorldCollision: two hits in one frame")
{
    CollisionScene test;
    const Entity floor = test.Create("Floor", {});
    const Entity ceiling = test.Create("Ceiling", {0.0f, 0.4f, 0.0f}, AxisAngle({0.0f, 0.0f, 1.0f}, 180.0f));
    ParticleSystem system = MakeCollisionSystem(ParticleCollisionType::Planes);
    system.collision_planes = {{floor.GetGuid()}, {ceiling.GetGuid()}};
    const Entity entity = test.AddSystem(system);
    test.Step();
    test.Write(entity, {MakeCollisionParticle({0.0f, 0.2f, 0.0f}, {0.0f, -8.0f, 0.0f})});
    test.RunFrame(0.1f);
    REQUIRE(test.Events().size() == 4);
    for (uint32_t i = 0; i < 4; ++i)
    {
        CAPTURE(i);
        CHECK(IsNear(test.Events()[i].point.y, i % 2 == 0 ? 0.1f : 0.3f, 0.0001f));
        CHECK(IsNear(test.Events()[i].normal.y, i % 2 == 0 ? 1.0f : -1.0f, 0.0001f));
    }
    CheckClose(test.Only(entity).position, {0.0f, 0.2f, 0.0f}, 0.0001f);
    CheckClose(test.Only(entity).velocity, {0.0f, -8.0f, 0.0f}, 0.0001f);
}

TEST_CASE("ParticleWorldCollision: ten thousand particles")
{
    CollisionScene test;
    test.AddWideFloor();
    for (uint32_t i = 0; i < 100; ++i)
    {
        test.AddBlock({-18.0f + 4.0f * static_cast<float>(i % 10), 0.5f, -18.0f + 4.0f * static_cast<float>(i / 10)},
                      {1.0f, 1.0f, 1.0f});
    }
    ParticleSystem system = MakeCollisionSystem(ParticleCollisionType::World);
    system.max_particles = 10000;
    system.gravity_modifier = MakeConstant(1.0f);
    const Entity entity = test.AddSystem(system);
    test.Step();
    std::vector<Particle> particles;
    for (uint32_t i = 0; i < 10000; ++i)
    {
        particles.push_back(MakeCollisionParticle(
            {-19.8f + 0.4f * static_cast<float>(i % 100), 3.0f, -19.8f + 0.4f * static_cast<float>(i / 100)},
            {1.0f, 0.0f, 0.5f}));
        particles.back().lifetime = 100.0f;
    }
    test.Write(entity, particles);

    SDEngine::Scene::ParticleSystemSystem updater;
    std::chrono::steady_clock::duration elapsed{};
    uint64_t event_count = 0;
    for (uint32_t frame = 0; frame < 160; ++frame)
    {
        SDEngine::Scene::SystemContext context{test.GetScene(), SDEngine::Scene::FrameTime{STEP_SECONDS, 0}};
        const auto begin = std::chrono::steady_clock::now();
        updater.Update(context);
        const auto end = std::chrono::steady_clock::now();
        if (frame >= 60)
        {
            elapsed += end - begin;
            event_count += test.Events().size();
        }
    }
    REQUIRE(event_count > 0);
    MESSAGE("10000 particles, World collision: " << std::chrono::duration<double, std::milli>(elapsed).count() / 100.0
                                                 << " ms per frame, " << event_count << " events in 100 frames");
}
