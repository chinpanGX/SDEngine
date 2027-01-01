#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <vector>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "Scene/ParticleCollisionTestHelpers.h"
#include "Scene/Particles/ParticleCollision.h"
#include "Scene/Particles/ParticleLimits.h"
#include "Scene/Particles/ParticlePlayback.h"
#include "Scene/Particles/ParticleSystemSystem.h"

namespace
{
    using SDEngine::Quaternion;
    using SDEngine::Vector3;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::Particle;
    using SDEngine::Scene::ParticleCollider;
    using SDEngine::Scene::ParticleCollisionEvent;
    using SDEngine::Scene::ParticleCollisionType;
    using SDEngine::Scene::ParticleHit;
    using SDEngine::Scene::ParticleLimit;
    using SDEngine::Scene::ParticlePlane;
    using SDEngine::Scene::ParticleSystem;
    using SDEngine::Tests::AxisAngle;
    using SDEngine::Tests::CheckClose;
    using SDEngine::Tests::COLLISION_GRAVITY;
    using SDEngine::Tests::CollisionScene;
    using SDEngine::Tests::GetLength;
    using SDEngine::Tests::IsSameBits;
    using SDEngine::Tests::MakeCollisionParticle;
    using SDEngine::Tests::MakeCollisionSystem;
    using SDEngine::Tests::MakeConstant;
    using SDEngine::Tests::MakeTwoConstants;
    using SDEngine::Tests::SimulationRun;

    constexpr float STEP_SECONDS = 0.02f;
    constexpr float TOLERANCE = 0.00001f;
    constexpr ParticleCollisionType COLLISION_TYPES[] = {ParticleCollisionType::Planes, ParticleCollisionType::World};

    // y = 0 の床に、1 つの粒を 1 刻みだけ当てる。
    struct PlaneRun
    {
        PlaneRun()
        {
            this->planes = {{.normal = {0.0f, 1.0f, 0.0f}, .world_normal = {0.0f, 1.0f, 0.0f}}};
            this->collider.on_hit = [this](const ParticleHit&) { ++this->hit_count; };
        }

        PlaneRun(const PlaneRun&) = delete;
        PlaneRun& operator=(const PlaneRun&) = delete;

        [[nodiscard]] Particle Move(Particle particle)
        {
            this->collider.planes = this->planes;
            const Vector3 total{particle.velocity.x + particle.added_velocity.x,
                                particle.velocity.y + particle.added_velocity.y,
                                particle.velocity.z + particle.added_velocity.z};
            MoveWithCollision(this->system, this->collider, total, STEP_SECONDS, particle);
            return particle;
        }

        [[nodiscard]] Particle Move(const Vector3& position, const Vector3& velocity)
        {
            return this->Move(MakeCollisionParticle(position, velocity));
        }

        ParticleSystem system;
        std::vector<ParticlePlane> planes;
        ParticleCollider collider;
        uint32_t hit_count = 0;
    };

    [[nodiscard]] ParticleSystem MakePrewarmSystem(ParticleCollisionType type)
    {
        ParticleSystem system = MakeCollisionSystem(type);
        system.start_lifetime = MakeConstant(1.0f);
        system.duration = 1.0f;
        system.prewarm = true;
        system.rate_over_time = MakeConstant(50.0f);
        system.gravity_modifier = MakeConstant(1.0f);
        system.collision_bounce = MakeConstant(0.5f);
        return system;
    }

    [[nodiscard]] bool HasRisingParticle(const std::vector<Particle>& particles)
    {
        return std::ranges::any_of(particles, [](const Particle& particle) { return particle.velocity.y > 0.0f; });
    }
}

TEST_CASE("ParticleCollision: the speed stays")
{
    PlaneRun run;
    const Particle moved = run.Move({0.0f, 0.15f, 0.0f}, {3.0f, -4.0f, 0.0f});
    CheckClose(moved.position, {0.06f, 0.13f, 0.0f}, TOLERANCE);
    CheckClose(moved.velocity, {3.0f, 4.0f, 0.0f}, TOLERANCE);
    CHECK(std::abs(GetLength(moved.velocity) - 5.0f) <= TOLERANCE);
    CHECK(run.hit_count == 1);
}

TEST_CASE("ParticleCollision: dampen and bounce")
{
    struct BounceCase
    {
        float dampen;
        float bounce;
        Vector3 expected;
    };
    const BounceCase cases[] = {{0.5f, 1.0f, {1.5f, 2.0f, 0.0f}},    {0.0f, 0.5f, {3.0f, 2.0f, 0.0f}},
                                {0.5f, 0.5f, {1.5f, 1.0f, 0.0f}},    {1.0f, 1.0f, {0.0f, 0.0f, 0.0f}},
                                {0.0f, 0.0f, {3.0f, 0.0f, 0.0f}},    {0.0f, 2.0f, {3.0f, 8.0f, 0.0f}},
                                {0.25f, 0.75f, {2.25f, 2.25f, 0.0f}}};
    PlaneRun run;
    for (const BounceCase& item : cases)
    {
        CAPTURE(item.dampen);
        CAPTURE(item.bounce);
        run.system.collision_dampen = MakeConstant(item.dampen);
        run.system.collision_bounce = MakeConstant(item.bounce);
        CheckClose(run.Move({0.0f, 0.15f, 0.0f}, {3.0f, -4.0f, 0.0f}).velocity, item.expected, TOLERANCE);
    }
}

TEST_CASE("ParticleCollision: the added velocity")
{
    PlaneRun run;
    Particle particle = MakeCollisionParticle({0.0f, 0.15f, 0.0f}, {1.0f, 0.0f, 0.0f});
    particle.added_velocity = {2.0f, -5.0f, 0.0f};
    CheckClose(run.Move(particle).velocity, {1.0f, 10.0f, 0.0f}, TOLERANCE);

    // 更新の中でも、足した速度を覚えて引く。
    SimulationRun simulation;
    simulation.system = run.system;
    simulation.system.velocity_over_lifetime_enabled = true;
    simulation.system.velocity_over_lifetime_x = MakeConstant(2.0f);
    simulation.system.velocity_over_lifetime_y = MakeConstant(-5.0f);
    simulation.step.collider = &run.collider;
    particle.added_velocity = {};
    simulation.simulation.SetParticles(std::span(&particle, 1));
    REQUIRE(simulation.Advance(STEP_SECONDS) == 1);
    CheckClose(simulation.CopyParticles().front().velocity, {1.0f, 10.0f, 0.0f}, TOLERANCE);
}

TEST_CASE("ParticleCollision: lifetime loss")
{
    for (const float loss : {0.3f, 1.0f})
    {
        CAPTURE(loss);
        PlaneRun planes;
        SimulationRun run;
        run.system = planes.system;
        run.system.emission_enabled = false;
        run.system.collision_lifetime_loss = MakeConstant(loss);
        planes.collider.planes = planes.planes;
        run.step.collider = &planes.collider;
        const Particle particle = MakeCollisionParticle({0.0f, 0.15f, 0.0f}, {3.0f, -4.0f, 0.0f});
        run.simulation.SetParticles(std::span(&particle, 1));
        REQUIRE(run.Advance(STEP_SECONDS) == 1);
        CHECK(run.CopyParticles().front().age == doctest::Approx(loss == 1.0f ? 5.0f : 1.52f));
        CHECK(run.Advance(STEP_SECONDS) == (loss == 1.0f ? 0 : 1));
    }
}

TEST_CASE("ParticleCollision: from behind the plane")
{
    PlaneRun run;
    CheckClose(run.Move({0.0f, -2.0f, 0.0f}, {1.0f, -1.0f, 0.0f}).position, {0.02f, 2.22f, 0.0f}, TOLERANCE);
}

TEST_CASE("ParticleCollision: parallel and still particles")
{
    PlaneRun run;
    const Particle sliding = run.Move({0.0f, 0.05f, 0.0f}, {1.0f, 0.0f, 0.0f});
    CheckClose(sliding.position, {0.02f, 0.05f, 0.0f}, TOLERANCE);
    CHECK(sliding.velocity == Vector3{1.0f, 0.0f, 0.0f});
    const Particle still = run.Move({0.0f, 0.05f, 0.0f}, {});
    CHECK(still.position == Vector3{0.0f, 0.05f, 0.0f});
    CHECK(still.velocity == Vector3{});
    CHECK(run.hit_count == 0);
}

TEST_CASE("ParticleCollision: the first plane wins")
{
    PlaneRun run;
    run.planes.push_back({.normal = {1.0f, 0.0f, 0.0f}, .world_normal = {1.0f, 0.0f, 0.0f}});
    const Particle moved = run.Move({0.15f, 0.25f, 0.0f}, {-10.0f, -10.0f, 0.0f});
    CheckClose(moved.position, {-0.05f, 0.15f, 0.0f}, TOLERANCE);
    CheckClose(moved.velocity, {-10.0f, 10.0f, 0.0f}, TOLERANCE);
}

TEST_CASE("ParticleCollision: ratios change at every hit")
{
    PlaneRun run;
    run.system.collision_dampen = MakeTwoConstants(0.0f, 1.0f);
    const auto hit = [&run](uint32_t seed, float age) {
        Particle particle = MakeCollisionParticle({0.0f, 0.15f, 0.0f}, {3.0f, -4.0f, 0.0f});
        particle.seed = seed;
        particle.age = age;
        return run.Move(particle).velocity;
    };
    uint32_t changed = 0;
    for (uint32_t seed = 1; seed <= 100; ++seed)
    {
        const Vector3 first = hit(seed, 0.1f);
        changed += std::abs(first.x - hit(seed, 0.2f).x) > TOLERANCE ? 1 : 0;
        CHECK(IsSameBits(first, hit(seed, 0.1f)));
    }
    CHECK(changed >= 99);
}

TEST_CASE("ParticleCollision: curves use the start")
{
    PlaneRun run;
    run.system.collision_dampen = {
        .min_max_state = SDEngine::MinMaxCurveMode::Curve,
        .scalar = 1.0f,
        .max_curve = {.keys = {{.time = 0.0f, .value = 0.2f, .in_slope = 0.8f, .out_slope = 0.8f},
                               {.time = 1.0f, .value = 1.0f, .in_slope = 0.8f, .out_slope = 0.8f}}}};
    for (const float age : {0.1f, 2.5f, 4.5f})
    {
        CAPTURE(age);
        Particle particle = MakeCollisionParticle({0.0f, 0.15f, 0.0f}, {3.0f, -4.0f, 0.0f});
        particle.age = age;
        CheckClose(run.Move(particle).velocity, {2.4f, 3.2f, 0.0f}, TOLERANCE);
    }
}

TEST_CASE("ParticleCollision: invalid particles are kept")
{
    PlaneRun planes;
    planes.collider.planes = planes.planes;
    ParticleCollider world;
    world.on_hit = planes.collider.on_hit;
    uint32_t sweep_count = 0;
    world.sweep = [&sweep_count](const Vector3&, float, const Vector3&) {
        ++sweep_count;
        return std::optional(SDEngine::Scene::ParticleSweepHit{.normal = {0.0f, 1.0f, 0.0f}});
    };
    constexpr float POSITIVE_INFINITY = std::numeric_limits<float>::infinity();
    using Field = float& (*)(Particle&);
    constexpr Field FIELDS[] = {[](Particle& particle) -> float& { return particle.position.y; },
                                [](Particle& particle) -> float& { return particle.velocity.y; },
                                [](Particle& particle) -> float& { return particle.start_size; }};
    for (const ParticleCollider* collider : {&planes.collider, &world})
    {
        for (const Field field : FIELDS)
        {
            for (const float value : {std::numeric_limits<float>::quiet_NaN(), POSITIVE_INFINITY, -POSITIVE_INFINITY})
            {
                SimulationRun run;
                run.system.emission_enabled = false;
                run.step.collider = collider;
                Particle particle = MakeCollisionParticle({0.0f, 0.05f, 0.0f}, {3.0f, -4.0f, 0.0f});
                field(particle) = value;
                run.simulation.SetParticles(std::span(&particle, 1));
                CHECK(run.Advance(STEP_SECONDS, 3) == 1);
            }
        }
    }
    CHECK(planes.hit_count == 0);
    CHECK(sweep_count == 0);
}

TEST_CASE("ParticleCollision: off keeps the motion")
{
    SimulationRun run;
    run.system.rate_over_time = MakeConstant(0.0f);
    run.system.shape_enabled = false;
    run.system.start_speed = MakeConstant(5.0f);
    run.system.gravity_modifier = MakeConstant(1.0f);
    run.system.noise_enabled = true;
    run.system.velocity_over_lifetime_enabled = true;
    run.system.velocity_over_lifetime_x = MakeConstant(1.0f);
    run.system.force_over_lifetime_enabled = true;
    run.system.force_over_lifetime_y = MakeConstant(2.0f);
    run.step.gravity = COLLISION_GRAVITY;
    run.Start(1);
    REQUIRE(run.Emit(3) == 3);
    REQUIRE(run.Advance(STEP_SECONDS, 50) == 3);
    // 当たりを足す前のコードで記録した値。同じ所から出る粒なので、3 つとも同じ値になる。
    for (const Particle& particle : run.CopyParticles())
    {
        CHECK(std::bit_cast<uint32_t>(particle.position.x) == 0x3F63844Bu);
        CHECK(std::bit_cast<uint32_t>(particle.position.y) == 0xC07DD818u);
        CHECK(std::bit_cast<uint32_t>(particle.position.z) == 0x40A7C7B0u);
        CHECK(std::bit_cast<uint32_t>(particle.velocity.x) == 0x00000000u);
        CHECK(std::bit_cast<uint32_t>(particle.velocity.y) == 0xC0F9EB82u);
        CHECK(std::bit_cast<uint32_t>(particle.velocity.z) == 0x40A00000u);
    }
}

TEST_CASE("ParticleCollision: limits")
{
    struct LimitCase
    {
        ParticleLimit limit;
        float default_value;
        float min;
        float max;
    };
    constexpr float MAX_FLOAT = std::numeric_limits<float>::max();
    const LimitCase cases[] = {
        {SDEngine::Scene::PARTICLE_COLLISION_DAMPEN, 0.0f, 0.0f, 1.0f},
        {SDEngine::Scene::PARTICLE_COLLISION_BOUNCE, 1.0f, 0.0f, 2.0f},
        {SDEngine::Scene::PARTICLE_COLLISION_LIFETIME_LOSS, 0.0f, 0.0f, 1.0f},
        {SDEngine::Scene::PARTICLE_COLLISION_RADIUS_SCALE, 1.0f, 0.0001f, MAX_FLOAT},
    };
    for (const LimitCase& item : cases)
    {
        CHECK(LimitParticleValue(-10.0f, item.limit) == item.min);
        CHECK(LimitParticleValue(item.min, item.limit) == item.min);
        CHECK(LimitParticleValue(MAX_FLOAT, item.limit) == item.max);
        CHECK(LimitParticleValue(std::numeric_limits<float>::quiet_NaN(), item.limit) == item.default_value);
        CHECK(LimitParticleValue(std::numeric_limits<float>::infinity(), item.limit) == item.default_value);
        CHECK(LimitParticleValue(-std::numeric_limits<float>::infinity(), item.limit) == item.default_value);
    }
}

TEST_CASE("ParticleCollision: planes in a scene")
{
    struct PlaneCase
    {
        float degrees;
        Particle particle;
        Vector3 position;
        Vector3 velocity;
        Vector3 event_point;
        Vector3 event_normal;
        Vector3 event_velocity;
    };
    const PlaneCase cases[] = {{0.0f,
                                MakeCollisionParticle({0.0f, 0.15f, 0.0f}, {0.0f, -5.0f, 0.0f}),
                                {0.0f, 0.15f, 0.0f},
                                {0.0f, 5.0f, 0.0f},
                                {0.0f, 0.3f, 0.0f},
                                {0.0f, 1.0f, 0.0f},
                                {0.0f, -15.0f, 0.0f}},
                               {90.0f,
                                MakeCollisionParticle({-0.15f, 0.0f, 0.0f}, {5.0f, 0.0f, 0.0f}),
                                {-0.15f, 0.0f, 0.0f},
                                {-5.0f, 0.0f, 0.0f},
                                {-0.4f, 0.0f, 0.0f},
                                {-1.0f, 0.0f, 0.0f},
                                {20.0f, 0.0f, 0.0f}},
                               {45.0f,
                                MakeCollisionParticle({-0.12f, 0.09f, 0.0f}, {4.0f, -3.0f, 0.0f}),
                                {-0.12f, 0.09f, 0.0f},
                                {-4.0f, 3.0f, 0.0f},
                                {-0.32f, 0.18f, 0.0f},
                                {-0.70711f, 0.70711f, 0.0f},
                                {16.0f, -9.0f, 0.0f}}};
    for (const PlaneCase& item : cases)
    {
        CAPTURE(item.degrees);
        CollisionScene test;
        const Entity missing = test.Create("Missing", {0.0f, 100.0f, 0.0f});
        const Entity plane = test.Create("Plane", {}, AxisAngle({0.0f, 0.0f, 1.0f}, item.degrees));
        ParticleSystem system = MakeCollisionSystem(ParticleCollisionType::Planes);
        system.simulation_space = SDEngine::Scene::ParticleSimulationSpace::Local;
        system.collision_planes = {{missing.GetGuid()}, {plane.GetGuid()}};
        test.GetScene().Destroy(missing.GetGuid());
        test.GetScene().FlushEntityCommands({});
        const Entity entity = test.AddSystem(system, {}, {}, {4.0f, 3.0f, 2.0f});
        test.Step();
        test.Write(entity, {item.particle});
        test.Step();

        const Particle moved = test.Only(entity);
        CheckClose(moved.position, item.position, 0.0001f);
        CheckClose(moved.velocity, item.velocity, 0.0001f);
        REQUIRE(test.Events().size() == 1);
        const ParticleCollisionEvent event = test.Events().front();
        CHECK(event.particle_system == entity.GetGuid());
        CHECK(event.entity == plane.GetGuid());
        CheckClose(event.point, item.event_point, 0.0001f);
        CheckClose(event.normal, item.event_normal, 0.0001f);
        CheckClose(event.velocity, item.event_velocity, 0.0001f);
    }
}

TEST_CASE("ParticleCollision: prewarm")
{
    for (const ParticleCollisionType type : COLLISION_TYPES)
    {
        CAPTURE(static_cast<int32_t>(type));
        CollisionScene test;
        ParticleSystem system = MakePrewarmSystem(type);
        system.play_on_awake = false;
        test.AddFloorFor(system);
        const Entity entity = test.AddSystem(system, {0.0f, 1.0f, 0.0f});
        test.Step();
        SDEngine::Scene::ParticleInstance instance;
        StartParticleInstance(test.GetScene(), entity, instance, COLLISION_GRAVITY, true);

        const auto particles = instance.simulation.GetParticles();
        CHECK(particles.size() >= 45);
        for (const Particle& particle : particles)
        {
            CHECK(particle.position.y >= 0.095f);
        }
        CHECK(HasRisingParticle({particles.begin(), particles.end()}));
    }
}

TEST_CASE("ParticleCollision: prewarm events")
{
    for (const ParticleCollisionType type : COLLISION_TYPES)
    {
        CAPTURE(static_cast<int32_t>(type));
        const auto check_prewarm = [type](CollisionScene& test) {
            REQUIRE(test.Events().size() >= 33);
            CHECK(test.Events().size() <= 42);
            const ParticleCollisionEvent first = test.Events().front();
            const float tolerance = type == ParticleCollisionType::Planes ? 0.0001f : 0.005f;
            CheckClose(first.point, {0.0f, 0.1f, 0.0f}, tolerance);
            CheckClose(first.normal, {0.0f, 1.0f, 0.0f}, tolerance);
            CHECK(first.velocity.y <= -3.9f);
            CHECK(first.velocity.y >= -4.6f);
            test.Step();
            CHECK(test.Events().size() >= 1);
            CHECK(test.Events().size() <= 4);
        };
        {
            CollisionScene test;
            ParticleSystem system = MakePrewarmSystem(type);
            test.AddFloorFor(system);
            test.AddSystem(system, {0.0f, 1.0f, 0.0f});
            test.Step();
            check_prewarm(test);
        }
        {
            CollisionScene test;
            ParticleSystem system = MakePrewarmSystem(type);
            system.play_on_awake = false;
            test.AddFloorFor(system);
            const Entity entity = test.AddSystem(system, {0.0f, 1.0f, 0.0f});
            test.Step();
            SDEngine::Scene::ParticleControl(test.GetScene(), entity).Play();
            CHECK(test.Events().empty());
            test.Step();
            check_prewarm(test);
        }
        {
            CollisionScene test;
            ParticleSystem system = MakePrewarmSystem(type);
            system.collision_send_messages = false;
            test.AddFloorFor(system);
            test.AddSystem(system, {0.0f, 1.0f, 0.0f});
            test.Step();
            CHECK(test.Events().empty());
            test.Step();
            CHECK(test.Events().empty());
        }
    }
}

TEST_CASE("ParticleCollision: emitted particles wait for the next step")
{
    CollisionScene test;
    ParticleSystem system = MakeCollisionSystem(ParticleCollisionType::Planes);
    system.start_speed = MakeConstant(5.0f);
    test.AddFloorFor(system);
    const Entity entity = test.AddSystem(system, {0.0f, 0.05f, 0.0f}, AxisAngle({1.0f, 0.0f, 0.0f}, 90.0f));
    test.Step();
    SDEngine::Scene::ParticleControl(test.GetScene(), entity).Emit(1);
    CheckClose(test.Only(entity).position, {0.0f, 0.05f, 0.0f}, 0.0001f);
    CheckClose(test.Only(entity).velocity, {0.0f, -5.0f, 0.0f}, 0.0001f);
    test.Step();
    CheckClose(test.Only(entity).position, {0.0f, 0.25f, 0.0f}, 0.0001f);
    CheckClose(test.Only(entity).velocity, {0.0f, 5.0f, 0.0f}, 0.0001f);
}

TEST_CASE("ParticleCollision: too many events")
{
    CollisionScene test;
    ParticleSystem system = MakeCollisionSystem(ParticleCollisionType::Planes);
    system.max_particles = 70000;
    test.AddFloorFor(system);
    const Entity entity = test.AddSystem(system);
    test.Step();
    const std::vector<Particle> particles(70000, MakeCollisionParticle({0.0f, 0.15f, 0.0f}, {0.0f, -5.0f, 0.0f}));
    const SDEngine::Tests::ParticleCategoryWarningCounter warnings;
    for (uint32_t frame = 0; frame < 2; ++frame)
    {
        test.Write(entity, particles);
        test.Step();
        CHECK(test.Events().size() == 65536);
        const std::vector<Particle> moved = test.Particles(entity);
        CHECK(moved.size() == 70000);
        CHECK(std::ranges::all_of(moved, [](const Particle& particle) { return particle.velocity.y > 0.0f; }));
    }
    CHECK(warnings.count == 1);
}

TEST_CASE("ParticleCollision: a steady state does not allocate")
{
    for (const ParticleCollisionType type : COLLISION_TYPES)
    {
        CAPTURE(static_cast<int32_t>(type));
        CollisionScene test;
        ParticleSystem system = MakeCollisionSystem(type);
        system.gravity_modifier = MakeConstant(1.0f);
        system.collision_bounce = MakeConstant(0.0f);
        test.AddFloorFor(system);
        const Entity entity = test.AddSystem(system);
        test.Step();
        std::vector<Particle> particles;
        for (uint32_t i = 0; i < 1000; ++i)
        {
            particles.push_back(
                MakeCollisionParticle({static_cast<float>(i) * 0.01f, 0.101f, 0.0f}, {1.0f, 0.0f, 0.0f}));
            particles.back().lifetime = 100.0f;
        }
        test.Write(entity, particles);

        SDEngine::Scene::ParticleSystemSystem updater;
        uint64_t event_count = 0;
        const auto run_frames = [&](uint32_t count) {
            for (uint32_t frame = 0; frame < count; ++frame)
            {
                SDEngine::Scene::SystemContext context{test.GetScene(), SDEngine::Scene::FrameTime{STEP_SECONDS, 0}};
                updater.Update(context);
                event_count += test.Events().size();
            }
        };
        run_frames(60);
        event_count = 0;
        const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
        run_frames(100);
        const uint64_t after = SDEngine::Tests::GetThreadAllocationCount();
        REQUIRE(event_count == 100000);
        INFO("allocations in 100 frames: " << (after - before));
#ifdef NDEBUG
        CHECK(after - before == 0);
#endif
    }
}
