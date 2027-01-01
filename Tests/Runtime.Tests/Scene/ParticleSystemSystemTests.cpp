#include <array>
#include <cmath>
#include <optional>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/PhysicsManagerFile.h"
#include "Common/AllocationCounter.h"
#include "Common/TestGuid.h"
#include "Core/Log.h"
#include "Core/Math.h"
#include "Core/TaskScheduler.h"
#include "Scene/EntityInfo.h"
#include "Scene/ParticleSceneTestHelpers.h"
#include "Scene/ParticleTestHelpers.h"
#include "Scene/Particles/ParticleScene.h"
#include "Scene/Particles/ParticleSystem.h"
#include "Scene/PlayController.h"
#include "Scene/Scene.h"
#include "Scene/SceneManagerTestScene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"
#include "Scene/Transform.h"

// シーンの中で、Particle System を再生する。ランタイムと同じ SystemRunner で回す。
namespace
{
    using SDEngine::Quaternion;
    using SDEngine::Vector3;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::EntityInfo;
    using SDEngine::Scene::FrameAdvance;
    using SDEngine::Scene::Particle;
    using SDEngine::Scene::ParticleDeltaTime;
    using SDEngine::Scene::ParticleInstance;
    using SDEngine::Scene::ParticlePlayState;
    using SDEngine::Scene::ParticleScalingMode;
    using SDEngine::Scene::ParticleShapeType;
    using SDEngine::Scene::ParticleSimulationSpace;
    using SDEngine::Scene::ParticleStopAction;
    using SDEngine::Scene::ParticleSystem;
    using SDEngine::Scene::Transform;
    using SDEngine::Tests::CopyParticles;
    using SDEngine::Tests::FindRow;
    using SDEngine::Tests::FRAMES_PER_SECOND;
    using SDEngine::Tests::IsActive;
    using SDEngine::Tests::MakeBurst;
    using SDEngine::Tests::MakeConstant;
    using SDEngine::Tests::MakeLine;
    using SDEngine::Tests::MakeSystem;
    using SDEngine::Tests::MakeTwoConstants;
    using SDEngine::Tests::ParticleFixture;
    using SDEngine::Tests::SetActive;
    using SDEngine::Tests::TestGuid;

    constexpr FrameAdvance STOPPED{};
    constexpr FrameAdvance STEPPING{.run_play_only = true, .is_step = true};
    // Y 軸に 90 度と、X 軸に 90 度。
    const float HALF = std::sqrt(0.5f);
    const Quaternion TURN_Y{0.0f, HALF, 0.0f, HALF};
    const Quaternion TURN_X{HALF, 0.0f, 0.0f, HALF};

    // 動いた距離だけで出す、World の部品。
    [[nodiscard]] ParticleSystem MakeDistanceSystem(float rate_over_distance)
    {
        ParticleSystem system = MakeSystem();
        system.simulation_space = ParticleSimulationSpace::World;
        system.rate_over_time = MakeConstant(0.0f);
        system.rate_over_distance = MakeConstant(rate_over_distance);
        return system;
    }

    // 縁だけの円から、0 秒に 10 個出す。
    [[nodiscard]] ParticleSystem MakeCircleSystem()
    {
        ParticleSystem system = MakeSystem();
        system.start_speed = MakeConstant(1.0f);
        system.rate_over_time = MakeConstant(0.0f);
        system.bursts = {MakeBurst(0.0f, 10.0f)};
        system.shape_enabled = true;
        system.shape_type = ParticleShapeType::Circle;
        system.shape_radius = 1.0f;
        system.shape_radius_thickness = 0.0f;
        return system;
    }

    // Looping がオフで、1 秒出して、粒が 1 秒で消える。
    [[nodiscard]] ParticleSystem MakeShortSystem(ParticleStopAction action)
    {
        ParticleSystem system = MakeSystem();
        system.looping = false;
        system.duration = 1.0f;
        system.start_lifetime = MakeConstant(1.0f);
        system.stop_action = action;
        return system;
    }

    [[nodiscard]] bool IsNineOrTen(size_t count)
    {
        return count == 9 || count == 10;
    }

    [[nodiscard]] float RadiusOf(const Particle& particle, const Vector3& scale)
    {
        return SDEngine::Length(
            {particle.position.x * scale.x, particle.position.y * scale.y, particle.position.z * scale.z});
    }

    // 0 秒に、止まった粒を 1 つだけ出す。
    [[nodiscard]] ParticleSystem MakeOneParticleSystem()
    {
        ParticleSystem system = MakeSystem();
        system.rate_over_time = MakeConstant(0.0f);
        system.bursts = {MakeBurst(0.0f, 1.0f)};
        return system;
    }

    void SetVelocity(ParticleSystem& system, const Vector3& value, ParticleSimulationSpace space)
    {
        system.velocity_over_lifetime_enabled = true;
        system.velocity_over_lifetime_x = MakeConstant(value.x);
        system.velocity_over_lifetime_y = MakeConstant(value.y);
        system.velocity_over_lifetime_z = MakeConstant(value.z);
        system.velocity_over_lifetime_space = space;
    }

    void SetForce(ParticleSystem& system, const Vector3& value, ParticleSimulationSpace space)
    {
        system.force_over_lifetime_enabled = true;
        system.force_over_lifetime_x = MakeConstant(value.x);
        system.force_over_lifetime_y = MakeConstant(value.y);
        system.force_over_lifetime_z = MakeConstant(value.z);
        system.force_over_lifetime_space = space;
    }

    void CheckNear(const Vector3& actual, const Vector3& expected)
    {
        CHECK(std::abs(actual.x - expected.x) <= 0.001f);
        CHECK(std::abs(actual.y - expected.y) <= 0.001f);
        CHECK(std::abs(actual.z - expected.z) <= 0.001f);
    }

    // 粒が残るあいだは有効で、粒が 0 になったフレームの終わりに expectation が成り立つ。
    template <typename Expectation>
    void RunUntilEmpty(ParticleFixture& fixture, uint32_t id, int frames, Expectation&& expectation)
    {
        bool had_particles = false;
        bool is_checked = false;
        for (int frame = 0; frame < frames; ++frame)
        {
            fixture.Run();
            const std::optional<Entity> entity = fixture.scene.FindEntity(TestGuid(id));
            const size_t count = entity.has_value() ? fixture.Count(*entity) : 0;
            if (count > 0)
            {
                had_particles = true;
                REQUIRE(IsActive(*entity));
            }
            else if (had_particles && !is_checked)
            {
                is_checked = true;
                expectation(entity);
            }
        }
        CHECK(is_checked);
    }
}

TEST_CASE("ParticleSystemSystem: runs after the systems that move transforms")
{
    const auto schedule = SDEngine::Scene::BuildSchedule(SDEngine::Scene::SystemRegistry::Get().GetSystems());
    REQUIRE(schedule.has_value());
    const SDEngine::Scene::SystemRunner runner(*schedule);
    const auto order = runner.GetExecutionOrder()[static_cast<size_t>(SDEngine::FrameTiming::Simulation)];
    REQUIRE_FALSE(order.empty());
    CHECK(order.back() == "ParticleSystemSystem");
}

TEST_CASE("ParticleSystemSystem: play on awake")
{
    ParticleFixture fixture;
    ParticleSystem off = MakeSystem();
    off.play_on_awake = false;
    const Entity playing = fixture.Add(1, MakeSystem());
    const Entity waiting = fixture.Add(2, off);
    fixture.RunFrames(FRAMES_PER_SECOND);
    CHECK(IsNineOrTen(fixture.Count(playing)));
    CHECK(fixture.Count(waiting) == 0);
    REQUIRE(fixture.Row(waiting) != nullptr);
    CHECK(fixture.Row(waiting)->play_state == ParticlePlayState::Stopped);
}

TEST_CASE("ParticleSystemSystem: edit mode emits nothing")
{
    ParticleFixture fixture;
    fixture.Add(1, MakeSystem());
    fixture.RunFrames(FRAMES_PER_SECOND, STOPPED);
    CHECK(fixture.scene.GetParticleScene() == nullptr);
}

TEST_CASE("ParticleSystemSystem: pause and step")
{
    for (const ParticleDeltaTime delta_time : {ParticleDeltaTime::Scaled, ParticleDeltaTime::Unscaled})
    {
        CAPTURE(static_cast<int>(delta_time));
        ParticleFixture fixture;
        ParticleSystem system = MakeSystem();
        system.delta_time = delta_time;
        const Entity entity = fixture.Add(1, system);
        fixture.RunFrames(FRAMES_PER_SECOND);
        const std::vector<Particle> before = fixture.Particles(entity);
        REQUIRE(IsNineOrTen(before.size()));

        fixture.RunFrames(10, STOPPED);
        REQUIRE(fixture.Row(entity) != nullptr);
        const std::vector<Particle> paused = fixture.Particles(entity);
        REQUIRE(paused.size() == before.size());
        for (size_t i = 0; i < before.size(); ++i)
        {
            CHECK(paused[i].age == before[i].age);
        }

        fixture.Run(0.5f, STEPPING);
        const std::vector<Particle> stepped = fixture.Particles(entity);
        REQUIRE(stepped.size() >= before.size());
        CHECK(std::abs(stepped[0].age - before[0].age - 1.0f / 60.0f) <= 0.0001f);
    }
}

TEST_CASE("ParticleSystemSystem: a paused component")
{
    ParticleFixture fixture;
    ParticleSystem system = MakeSystem();
    system.simulation_space = ParticleSimulationSpace::World;
    system.rate_over_distance = MakeConstant(2.0f);
    const Entity entity = fixture.Add(1, system);
    fixture.RunFrames(FRAMES_PER_SECOND);
    const std::vector<Particle> before = fixture.Particles(entity);
    REQUIRE(IsNineOrTen(before.size()));

    fixture.Row(entity)->play_state = ParticlePlayState::Paused;
    for (int frame = 0; frame < 10; ++frame)
    {
        entity.Get<Transform>().local_position.x += 1.0f;
        fixture.Run();
    }
    entity.Get<Transform>().local_scale = {2.0f, 2.0f, 2.0f};
    fixture.Run();

    const std::vector<Particle> after = fixture.Particles(entity);
    REQUIRE(after.size() == before.size());
    for (size_t i = 0; i < before.size(); ++i)
    {
        CHECK(after[i].age == before[i].age);
    }
    const ParticleInstance& row = *fixture.Row(entity);
    CHECK(row.previous_world.m[3][0] == 0.0f);
    CHECK(row.size_scale == Vector3{2.0f, 2.0f, 2.0f});
}

TEST_CASE("ParticleSystemSystem: time scale zero")
{
    SUBCASE("scaled and unscaled")
    {
        ParticleFixture fixture;
        ParticleSystem unscaled_system = MakeSystem();
        unscaled_system.delta_time = ParticleDeltaTime::Unscaled;
        const Entity scaled = fixture.Add(1, MakeSystem());
        const Entity unscaled = fixture.Add(2, unscaled_system);
        fixture.runner->GetGameClock().SetTimeScale(0.0f);
        fixture.RunFrames(FRAMES_PER_SECOND);
        CHECK(fixture.Count(scaled) == 0);
        CHECK(IsNineOrTen(fixture.Count(unscaled)));
    }
    SUBCASE("the distance moved while stopped")
    {
        ParticleFixture fixture;
        const Entity entity = fixture.Add(1, MakeDistanceSystem(2.0f));
        fixture.Run(0.0f);
        fixture.runner->GetGameClock().SetTimeScale(0.0f);
        entity.Get<Transform>().local_position.x = 3.0f;
        fixture.Run();
        CHECK(fixture.Count(entity) == 0);
        fixture.runner->GetGameClock().SetTimeScale(1.0f);
        fixture.RunFrames(FRAMES_PER_SECOND);
        CHECK(fixture.Count(entity) == 0);
    }
}

TEST_CASE("ParticleSystemSystem: simulation speed")
{
    ParticleFixture fixture;
    ParticleSystem system = MakeSystem();
    system.simulation_speed = 2.0f;
    const Entity entity = fixture.Add(1, system);
    fixture.RunFrames(FRAMES_PER_SECOND);
    const std::vector<Particle> particles = fixture.Particles(entity);
    REQUIRE((particles.size() == 19 || particles.size() == 20));
    CHECK(std::abs(particles[0].age - 1.9f) <= 0.01f);
}

TEST_CASE("ParticleSystemSystem: the seed")
{
    ParticleSystem system = MakeSystem();
    system.start_lifetime = MakeTwoConstants(1.0f, 5.0f);
    system.start_speed = MakeTwoConstants(1.0f, 3.0f);
    system.random_seed = 7;

    // 1 秒再生し、無効にして 1 フレーム、有効に戻して、もう 1 秒再生する。
    const auto play_twice = [](ParticleFixture& fixture, Entity entity) {
        fixture.RunFrames(FRAMES_PER_SECOND);
        const std::vector<Particle> first = fixture.Particles(entity);
        entity.Get<ParticleSystem>().enabled = false;
        fixture.Run();
        entity.Get<ParticleSystem>().enabled = true;
        fixture.RunFrames(FRAMES_PER_SECOND);
        return std::pair(first, fixture.Particles(entity));
    };
    const auto has_different_lifetime = [](const std::vector<Particle>& a, const std::vector<Particle>& b) {
        for (size_t i = 0; i < a.size() && i < b.size(); ++i)
        {
            if (a[i].lifetime != b[i].lifetime)
            {
                return true;
            }
        }
        return false;
    };

    SUBCASE("a fixed seed repeats")
    {
        ParticleFixture fixture;
        const auto [first, second] = play_twice(fixture, fixture.Add(1, system));
        REQUIRE_FALSE(first.empty());
        REQUIRE(first.size() == second.size());
        for (size_t i = 0; i < first.size(); ++i)
        {
            CHECK(first[i].position == second[i].position);
        }
    }
    SUBCASE("two components started in the same frame differ")
    {
        system.auto_random_seed = true;
        ParticleFixture fixture;
        const Entity a = fixture.Add(1, system);
        const Entity b = fixture.Add(2, system);
        fixture.RunFrames(FRAMES_PER_SECOND);
        REQUIRE_FALSE(fixture.Particles(a).empty());
        CHECK(has_different_lifetime(fixture.Particles(a), fixture.Particles(b)));
    }
    SUBCASE("an automatic seed changes on every start")
    {
        system.auto_random_seed = true;
        ParticleFixture fixture;
        const auto [first, second] = play_twice(fixture, fixture.Add(1, system));
        REQUIRE_FALSE(first.empty());
        CHECK(has_different_lifetime(first, second));
    }
}

TEST_CASE("ParticleSystemSystem: world and local")
{
    for (const ParticleSimulationSpace space : {ParticleSimulationSpace::World, ParticleSimulationSpace::Local})
    {
        CAPTURE(static_cast<int>(space));
        ParticleFixture fixture;
        ParticleSystem system = MakeSystem();
        system.simulation_space = space;
        const Entity entity = fixture.Add(1, system);
        fixture.RunFrames(FRAMES_PER_SECOND);
        const std::vector<Particle> before = fixture.Particles(entity);
        REQUIRE(IsNineOrTen(before.size()));

        entity.Get<ParticleSystem>().emission_enabled = false;
        entity.Get<Transform>().local_position.x = 5.0f;
        fixture.Run();
        const std::vector<Particle> after = fixture.Particles(entity);
        REQUIRE(after.size() == before.size());
        // World は世界の位置、Local はエンティティから見た位置を持つ。どちらも、動かしても変わらない。
        for (size_t i = 0; i < before.size(); ++i)
        {
            CHECK(after[i].position == before[i].position);
        }
        const ParticleInstance& row = *fixture.Row(entity);
        CHECK(row.previous_world.m[3][0] == 5.0f);
    }
}

TEST_CASE("ParticleSystemSystem: disabling removes particles")
{
    ParticleFixture fixture;
    const Entity component = fixture.Add(1, MakeSystem());
    const Entity self = fixture.Add(2, MakeSystem());
    const Entity parent = *fixture.scene.CreateEntity(TestGuid(3));
    parent.Add(Transform{});
    const Entity child = fixture.Add(4, MakeSystem());
    REQUIRE(fixture.scene.SetParent(child, parent, 0).has_value());
    fixture.RunFrames(FRAMES_PER_SECOND);
    REQUIRE(IsNineOrTen(fixture.Count(component)));
    REQUIRE(IsNineOrTen(fixture.Count(self)));
    REQUIRE(IsNineOrTen(fixture.Count(child)));

    component.Get<ParticleSystem>().enabled = false;
    SetActive(self, false);
    SetActive(parent, false);
    fixture.Run();
    CHECK(fixture.Count(component) == 0);
    CHECK(fixture.Count(self) == 0);
    CHECK(fixture.Count(child) == 0);
}

TEST_CASE("ParticleSystemSystem: switching scenes removes particles")
{
    constexpr uint32_t A1 = 101;
    SDEngine::Tests::SceneSwitchFixture fixture(true);
    fixture.delta_seconds = SDEngine::Tests::PARTICLE_FRAME_SECONDS;
    fixture.AddScene(
        "A", SDEngine::Tests::MakeSceneYaml(SDEngine::Tests::SCENE_A_ENTITIES, {}, [](SDEngine::Scene::Scene& scene) {
            scene.FindEntity(TestGuid(A1))->Add(MakeSystem());
        }));
    fixture.AddScene("B", SDEngine::Tests::MakeSceneYaml(SDEngine::Tests::SCENE_B_ENTITIES));
    fixture.Start("A");
    for (int frame = 0; frame < FRAMES_PER_SECOND; ++frame)
    {
        fixture.RunFrame();
    }
    const Entity entity = *fixture.scene.FindEntity(TestGuid(A1));
    const std::vector<Particle> before = CopyParticles(fixture.scene, entity);
    REQUIRE(IsNineOrTen(before.size()));

    SUBCASE("the other scene")
    {
        fixture.manager.LoadScene(1);
        fixture.RunFrame();
        CHECK_FALSE(fixture.scene.FindEntity(TestGuid(A1)).has_value());
        CHECK(fixture.scene.GetParticleScene()->GetInstances().empty());
    }
    SUBCASE("a kept entity continues")
    {
        fixture.manager.DontDestroyOnLoad(entity);
        fixture.manager.LoadScene(1);
        fixture.RunFrame();
        REQUIRE(fixture.scene.GetParticleScene()->GetInstances().size() == 1);
        const std::vector<Particle> after = CopyParticles(fixture.scene, entity);
        REQUIRE(after.size() >= before.size());
        CHECK(after[0].age > before[0].age);
    }
    SUBCASE("the same scene again")
    {
        fixture.manager.LoadScene(0);
        fixture.RunFrame();
        REQUIRE(fixture.scene.GetParticleScene()->GetInstances().size() == 1);
        CHECK(fixture.scene.GetParticleScene()->GetInstances()[0].simulation.GetParticles().empty());
    }
}

TEST_CASE("ParticleSystemSystem: stop action")
{
    SUBCASE("none")
    {
        ParticleFixture fixture;
        fixture.Add(1, MakeShortSystem(ParticleStopAction::None));
        RunUntilEmpty(fixture, 1, 125, [&](const std::optional<Entity>& entity) {
            REQUIRE(entity.has_value());
            CHECK(IsActive(*entity));
            CHECK(fixture.Row(*entity)->play_state == ParticlePlayState::Stopped);
        });
    }
    SUBCASE("disable")
    {
        ParticleFixture fixture;
        fixture.Add(1, MakeShortSystem(ParticleStopAction::Disable)).Add(EntityInfo{});
        RunUntilEmpty(fixture, 1, 125, [](const std::optional<Entity>& entity) {
            REQUIRE(entity.has_value());
            CHECK_FALSE(IsActive(*entity));
        });
    }
    SUBCASE("disable without entity info")
    {
        ParticleFixture fixture;
        fixture.Add(1, MakeShortSystem(ParticleStopAction::Disable));
        RunUntilEmpty(fixture, 1, 125, [](const std::optional<Entity>& entity) {
            REQUIRE(entity.has_value());
            REQUIRE(entity->Has<EntityInfo>());
            CHECK_FALSE(entity->Read<EntityInfo>().is_active);
        });
    }
    SUBCASE("destroy")
    {
        ParticleFixture fixture;
        fixture.Add(1, MakeShortSystem(ParticleStopAction::Destroy));
        RunUntilEmpty(fixture, 1, 125, [](const std::optional<Entity>& entity) { CHECK_FALSE(entity.has_value()); });
    }
}

TEST_CASE("ParticleSystemSystem: a parent and a child are destroyed together")
{
    ParticleFixture fixture;
    const Entity parent = fixture.Add(1, MakeShortSystem(ParticleStopAction::Destroy));
    const Entity child = fixture.Add(2, MakeShortSystem(ParticleStopAction::Destroy));
    REQUIRE(fixture.scene.SetParent(child, parent, 0).has_value());
    fixture.RunFrames(125);
    CHECK_FALSE(fixture.scene.FindEntity(TestGuid(1)).has_value());
    CHECK_FALSE(fixture.scene.FindEntity(TestGuid(2)).has_value());
    fixture.Run();
    REQUIRE(fixture.scene.GetParticleScene() != nullptr);
    CHECK(fixture.scene.GetParticleScene()->GetInstances().empty());
}

TEST_CASE("ParticleSystemSystem: stop action after a manual stop")
{
    ParticleSystem system = MakeSystem();
    system.stop_action = ParticleStopAction::Disable;
    ParticleFixture fixture;
    const Entity entity = fixture.Add(1, system);
    fixture.RunFrames(FRAMES_PER_SECOND);
    REQUIRE(IsNineOrTen(fixture.Count(entity)));

    SUBCASE("stop emitting")
    {
        fixture.Row(entity)->simulation.StopEmitting();
        RunUntilEmpty(fixture, 1, 255, [](const std::optional<Entity>& found) { CHECK_FALSE(IsActive(*found)); });
    }
    SUBCASE("stop and clear")
    {
        ParticleInstance& row = *fixture.Row(entity);
        row.simulation.StopEmitting();
        row.simulation.Clear();
        row.play_state = ParticlePlayState::Stopped;
        CHECK(IsActive(entity));
        fixture.Run();
        CHECK_FALSE(IsActive(entity));
    }
    REQUIRE_FALSE(IsActive(entity));
    fixture.Run();
    SetActive(entity, true);
    fixture.RunFrames(FRAMES_PER_SECOND);
    CHECK(IsActive(entity));
    CHECK(IsNineOrTen(fixture.Count(entity)));
}

TEST_CASE("ParticleSystemSystem: the stop action runs once")
{
    ParticleFixture fixture;
    const Entity entity = fixture.Add(1, MakeShortSystem(ParticleStopAction::None));
    fixture.RunFrames(125);
    REQUIRE(fixture.Count(entity) == 0);
    entity.Get<ParticleSystem>().stop_action = ParticleStopAction::Disable;
    fixture.RunFrames(10);
    CHECK(IsActive(entity));
}

TEST_CASE("ParticleSystemSystem: enabling again restarts")
{
    ParticleSystem system = MakeSystem();
    system.bursts = {MakeBurst(0.5f, 5.0f)};
    const auto is_full = [](size_t count) { return count == 14 || count == 15; };

    SUBCASE("play on awake")
    {
        for (const bool is_paused : {false, true})
        {
            CAPTURE(is_paused);
            ParticleFixture fixture;
            const Entity entity = fixture.Add(1, system);
            fixture.RunFrames(FRAMES_PER_SECOND);
            REQUIRE(is_full(fixture.Count(entity)));
            if (is_paused)
            {
                fixture.Row(entity)->play_state = ParticlePlayState::Paused;
            }
            SetActive(entity, false);
            fixture.Run();
            CHECK(fixture.Count(entity) == 0);
            SetActive(entity, true);
            fixture.RunFrames(FRAMES_PER_SECOND);
            CHECK(is_full(fixture.Count(entity)));
        }
    }
    SUBCASE("not play on awake")
    {
        system.play_on_awake = false;
        ParticleFixture fixture;
        const Entity entity = fixture.Add(1, system);
        fixture.RunFrames(FRAMES_PER_SECOND);
        CHECK(fixture.Count(entity) == 0);
        SetActive(entity, false);
        fixture.Run();
        SetActive(entity, true);
        fixture.RunFrames(FRAMES_PER_SECOND);
        CHECK(fixture.Count(entity) == 0);
    }
}

TEST_CASE("ParticleSystemSystem: scaling mode")
{
    struct Row
    {
        ParticleScalingMode mode;
        float size;
        float radius_at_start;
        float radius_after_second;
    };
    constexpr std::array<Row, 3> ROWS = {{{ParticleScalingMode::Hierarchy, 6.0f, 6.0f, 12.0f},
                                          {ParticleScalingMode::Local, 2.0f, 2.0f, 4.0f},
                                          {ParticleScalingMode::Shape, 1.0f, 6.0f, 7.0f}}};
    for (const Row& expected : ROWS)
    {
        for (const ParticleSimulationSpace space : {ParticleSimulationSpace::Local, ParticleSimulationSpace::World})
        {
            CAPTURE(static_cast<int>(expected.mode));
            CAPTURE(static_cast<int>(space));
            // 重力なしと、重力ありを、同じ種で並べて動かす。高さの差が、落ちた長さ。
            ParticleFixture fixture;
            const Entity parent = *fixture.scene.CreateEntity(TestGuid(1));
            parent.Add(Transform{.local_scale = {3.0f, 3.0f, 3.0f}});
            ParticleSystem system = MakeCircleSystem();
            system.scaling_mode = expected.mode;
            system.simulation_space = space;
            const Transform transform{.local_scale = {2.0f, 2.0f, 2.0f}};
            const Entity floating = fixture.Add(2, system, transform);
            system.gravity_modifier = MakeConstant(1.0f);
            const Entity falling = fixture.Add(3, system, transform);
            REQUIRE(fixture.scene.SetParent(floating, parent, 0).has_value());
            REQUIRE(fixture.scene.SetParent(falling, parent, 1).has_value());

            fixture.Run(0.0f);
            const ParticleInstance& row = *fixture.Row(floating);
            CHECK(std::abs(row.size_scale.x - expected.size) <= 0.001f);
            REQUIRE(fixture.Count(floating) == 10);
            for (const Particle& particle : fixture.Particles(floating))
            {
                CHECK(std::abs(RadiusOf(particle, fixture.Row(floating)->position_scale) - expected.radius_at_start) <=
                      0.01f);
            }

            fixture.RunFrames(FRAMES_PER_SECOND);
            const std::vector<Particle> still = fixture.Particles(floating);
            const std::vector<Particle> fallen = fixture.Particles(falling);
            REQUIRE(still.size() == 10);
            REQUIRE(fallen.size() == 10);
            const Vector3 scale = fixture.Row(floating)->position_scale;
            for (size_t i = 0; i < still.size(); ++i)
            {
                CHECK(std::abs(RadiusOf(still[i], scale) - expected.radius_after_second) <= 0.01f);
                CHECK(std::abs((still[i].position.y - fallen[i].position.y) * scale.y - 5.003f) <= 0.001f);
            }
        }
    }
}

TEST_CASE("ParticleSystemSystem: the scale changes while particles live")
{
    for (const ParticleScalingMode mode :
         {ParticleScalingMode::Hierarchy, ParticleScalingMode::Local, ParticleScalingMode::Shape})
    {
        for (const ParticleSimulationSpace space : {ParticleSimulationSpace::Local, ParticleSimulationSpace::World})
        {
            CAPTURE(static_cast<int>(mode));
            CAPTURE(static_cast<int>(space));
            const bool follows_scale = space == ParticleSimulationSpace::Local && mode != ParticleScalingMode::Shape;
            ParticleFixture fixture;
            ParticleSystem system = MakeCircleSystem();
            system.scaling_mode = mode;
            system.simulation_space = space;
            const Entity entity = fixture.Add(1, system);
            const auto check_radius = [&](float expected) {
                const std::vector<Particle> particles = fixture.Particles(entity);
                REQUIRE(particles.size() == 10);
                for (const Particle& particle : particles)
                {
                    CHECK(std::abs(RadiusOf(particle, fixture.Row(entity)->position_scale) - expected) <= 0.01f);
                }
            };

            fixture.Run(0.0f);
            check_radius(1.0f);
            entity.Get<Transform>().local_scale = {2.0f, 2.0f, 2.0f};
            fixture.Run(0.0f);
            check_radius(follows_scale ? 2.0f : 1.0f);
            fixture.RunFrames(FRAMES_PER_SECOND);
            check_radius(follows_scale ? 4.0f : 2.0f);
        }
    }
}

TEST_CASE("ParticleSystemSystem: a rotated parent with a stretched axis")
{
    ParticleFixture fixture;
    ParticleSystem system = MakeSystem();
    system.scaling_mode = ParticleScalingMode::Hierarchy;
    const Entity parent = *fixture.scene.CreateEntity(TestGuid(1));
    parent.Add(Transform{.local_scale = {2.0f, 1.0f, 1.0f}});
    const Entity child = fixture.Add(2, system, Transform{.local_rotation = TURN_Y});
    REQUIRE(fixture.scene.SetParent(child, parent, 0).has_value());
    const Entity mirrored = fixture.Add(3, system, Transform{.local_scale = {1.0f, -2.0f, 1.0f}});
    fixture.Run();

    const Vector3 stretched = fixture.Row(child)->size_scale;
    CHECK(std::abs(stretched.x - 1.0f) <= 0.001f);
    CHECK(std::abs(stretched.y - 1.0f) <= 0.001f);
    CHECK(std::abs(stretched.z - 2.0f) <= 0.001f);
    const Vector3 flipped = fixture.Row(mirrored)->size_scale;
    CHECK(std::abs(flipped.x - 1.0f) <= 0.001f);
    CHECK(std::abs(flipped.y + 2.0f) <= 0.001f);
    CHECK(std::abs(flipped.z - 1.0f) <= 0.001f);
}

TEST_CASE("ParticleSystemSystem: a zero scale stays finite")
{
    ParticleFixture fixture;
    ParticleSystem system = MakeSystem();
    system.start_speed = MakeConstant(1.0f);
    system.gravity_modifier = MakeConstant(1.0f);
    const Transform transform{.local_position = {5.0f, 0.0f, 0.0f}, .local_rotation = TURN_Y, .local_scale = {}};
    system.simulation_space = ParticleSimulationSpace::World;
    system.scaling_mode = ParticleScalingMode::Shape;
    const Entity world = fixture.Add(1, system, transform);
    system.simulation_space = ParticleSimulationSpace::Local;
    system.scaling_mode = ParticleScalingMode::Hierarchy;
    const Entity local = fixture.Add(2, system, transform);
    fixture.RunFrames(FRAMES_PER_SECOND);

    const std::vector<Particle> world_particles = fixture.Particles(world);
    REQUIRE_FALSE(world_particles.empty());
    for (const Particle& particle : world_particles)
    {
        CHECK(std::abs(particle.velocity.x - 1.0f) <= 0.001f);
        CHECK(std::abs(particle.velocity.z) <= 0.001f);
        CHECK(std::abs(particle.position.x - (5.0f + particle.age)) <= 0.001f);
    }
    const std::vector<Particle> local_particles = fixture.Particles(local);
    REQUIRE_FALSE(local_particles.empty());
    for (const Particle& particle : local_particles)
    {
        CHECK(std::isfinite(particle.position.x));
        CHECK(std::isfinite(particle.position.y));
        CHECK(std::isfinite(particle.position.z));
    }
    CHECK(fixture.Row(local)->position_scale == Vector3{});
}

TEST_CASE("ParticleSystemSystem: a moving emitter")
{
    ParticleFixture fixture;
    ParticleSystem system = MakeSystem();
    system.simulation_space = ParticleSimulationSpace::World;
    const Entity entity = fixture.Add(1, system);
    fixture.Run(0.0f);
    entity.Get<Transform>().local_position.x = 1.05f;
    fixture.Run(1.05f);
    const std::vector<Particle> particles = fixture.Particles(entity);
    REQUIRE(particles.size() == 10);
    for (size_t i = 0; i < particles.size(); ++i)
    {
        CHECK(std::abs(particles[i].position.x - 0.1f * static_cast<float>(i + 1)) <= 0.001f);
    }
}

TEST_CASE("ParticleSystemSystem: a moving emitter by distance")
{
    for (const ParticleSimulationSpace space : {ParticleSimulationSpace::World, ParticleSimulationSpace::Local})
    {
        CAPTURE(static_cast<int>(space));
        ParticleFixture fixture;
        ParticleSystem system = MakeDistanceSystem(2.0f);
        system.simulation_space = space;
        const Entity entity = fixture.Add(1, system);
        fixture.Run(0.0f);
        for (int frame = 0; frame < 4; ++frame)
        {
            entity.Get<Transform>().local_position.x += 0.75f;
            fixture.Run();
        }
        const std::vector<Particle> particles = fixture.Particles(entity);
        REQUIRE(particles.size() == 6);
        for (size_t i = 0; i < particles.size(); ++i)
        {
            const float expected = space == ParticleSimulationSpace::World ? 0.5f * static_cast<float>(i + 1) : 0.0f;
            CHECK(std::abs(particles[i].position.x - expected) <= 0.001f);
            CHECK(std::abs(particles[i].position.y) <= 0.001f);
            CHECK(std::abs(particles[i].position.z) <= 0.001f);
        }
    }
}

TEST_CASE("ParticleSystemSystem: a turning emitter")
{
    ParticleFixture fixture;
    ParticleSystem system = MakeDistanceSystem(4.0f);
    system.start_speed = MakeConstant(1.0f);
    const Entity entity = fixture.Add(1, system);
    fixture.Run(0.0f);
    entity.Get<Transform>().local_position.x = 1.0f;
    entity.Get<Transform>().local_rotation = TURN_Y;
    fixture.Run();
    const std::vector<Particle> particles = fixture.Particles(entity);
    REQUIRE(particles.size() == 4);
    constexpr std::array<std::array<float, 2>, 4> VELOCITIES = {
        {{0.3827f, 0.9239f}, {0.7071f, 0.7071f}, {0.9239f, 0.3827f}, {1.0f, 0.0f}}};
    for (size_t i = 0; i < particles.size(); ++i)
    {
        CHECK(std::abs(particles[i].velocity.x - VELOCITIES[i][0]) <= 0.001f);
        CHECK(std::abs(particles[i].velocity.z - VELOCITIES[i][1]) <= 0.001f);
        CHECK(std::abs(particles[i].position.x - 0.25f * static_cast<float>(i + 1)) <= 0.02f);
    }
}

TEST_CASE("ParticleSystemSystem: the first frame leaves no trail")
{
    ParticleFixture fixture;
    ParticleSystem system = MakeDistanceSystem(2.0f);
    system.rate_over_time = MakeConstant(100.0f);
    const Entity entity = fixture.Add(1, system, Transform{.local_position = {100.0f, 0.0f, 0.0f}});
    const auto check = [&](float x) {
        const std::vector<Particle> particles = fixture.Particles(entity);
        REQUIRE(particles.size() == 2);
        for (const Particle& particle : particles)
        {
            CHECK(std::abs(particle.position.x - x) <= 0.001f);
        }
    };
    fixture.Run(0.025f);
    check(100.0f);

    SetActive(entity, false);
    fixture.Run();
    entity.Get<Transform>().local_position.x = 200.0f;
    SetActive(entity, true);
    fixture.Run(0.025f);
    check(200.0f);
}

TEST_CASE("ParticleSystemSystem: gravity follows the settings")
{
    for (const float gravity : {-9.81f, -1.0f})
    {
        CAPTURE(gravity);
        ParticleFixture fixture;
        SDEngine::Asset::PhysicsManagerSettings settings;
        settings.gravity = {0.0f, gravity, 0.0f};
        fixture.runner->SetPhysicsSettings(settings);
        ParticleSystem system = MakeSystem();
        system.gravity_modifier = MakeConstant(1.0f);
        const Entity entity = fixture.Add(1, system, Transform{.local_rotation = TURN_X});
        fixture.RunFrames(FRAMES_PER_SECOND);
        const std::vector<Particle> particles = fixture.Particles(entity);
        REQUIRE(IsNineOrTen(particles.size()));
        const SDEngine::Matrix4x4 rotation = SDEngine::MakeRotation({TURN_X.x, TURN_X.y, TURN_X.z, TURN_X.w});
        for (const Particle& particle : particles)
        {
            const SDEngine::Float3 velocity =
                SDEngine::TransformPoint({particle.velocity.x, particle.velocity.y, particle.velocity.z}, rotation);
            CHECK(std::abs(velocity.x) <= 0.01f);
            CHECK(std::abs(velocity.z) <= 0.01f);
            CHECK(std::abs(velocity.y - gravity * particle.age) <= 0.01f);
        }
    }
}

TEST_CASE("ParticleSystemSystem: adding and removing leaves nothing")
{
    ParticleFixture fixture;
    for (uint32_t i = 1; i <= 1000; ++i)
    {
        const Entity entity = fixture.Add(i, MakeSystem());
        fixture.Run();
        REQUIRE(fixture.scene.GetParticleScene()->GetInstances().size() == 1);
        if (i % 2 == 1)
        {
            entity.Remove<ParticleSystem>();
        }
        else
        {
            fixture.scene.DestroyEntity(entity);
        }
        fixture.Run();
    }
    fixture.Run();
    CHECK(fixture.scene.GetParticleScene()->GetInstances().empty());
}

TEST_CASE("ParticleSystemSystem: long frames are split")
{
    ParticleSystem system = MakeSystem();
    system.gravity_modifier = MakeConstant(1.0f);
    // TaskScheduler は同時に 1 つだけなので、1 つずつ作る。
    const auto play = [&system](float frame_seconds, int frames) {
        ParticleFixture fixture;
        const Entity entity = fixture.Add(1, system);
        for (int frame = 0; frame < frames; ++frame)
        {
            fixture.Run(frame_seconds);
        }
        return fixture.Particles(entity);
    };
    const std::vector<Particle> first = play(0.1f, 10);
    const std::vector<Particle> second = play(0.025f, 40);
    REQUIRE_FALSE(first.empty());
    REQUIRE(first.size() == second.size());
    for (size_t i = 0; i < first.size(); ++i)
    {
        CHECK(std::abs(first[i].position.y - second[i].position.y) <= 0.001f);
    }
    CHECK(first[0].position.y < -3.0f);
}

TEST_CASE("ParticleSystemSystem: a steady state does not allocate")
{
    ParticleFixture fixture;
    std::vector<Entity> movers;
    for (uint32_t i = 0; i < 10; ++i)
    {
        ParticleSystem system = MakeSystem();
        system.start_lifetime = MakeConstant(1.0f);
        if (i < 5)
        {
            system.simulation_space = ParticleSimulationSpace::World;
            system.rate_over_distance = MakeConstant(2.0f);
        }
        const Entity entity = fixture.Add(i + 1, system);
        if (i < 5)
        {
            movers.push_back(entity);
        }
    }
    const auto run_frames = [&](int count) {
        for (int frame = 0; frame < count; ++frame)
        {
            for (const Entity mover : movers)
            {
                mover.Get<Transform>().local_position.x += 0.1f;
            }
            fixture.Run();
        }
    };
    run_frames(60);
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    run_frames(100);
    const uint64_t after = SDEngine::Tests::GetThreadAllocationCount();
    INFO("allocations in 100 frames: " << (after - before));
#ifdef NDEBUG
    CHECK(after - before == 0);
#endif
    for (uint32_t i = 0; i < 10; ++i)
    {
        CHECK(fixture.Count(*fixture.scene.FindEntity(TestGuid(i + 1))) > 0);
    }
}

TEST_CASE("ParticleForces: mixed modes log once")
{
    const auto count_errors = [](ParticleFixture& fixture) {
        uint32_t count = 0;
        const SDEngine::LogSinkHandle handle = SDEngine::AddLogSink([&count](const SDEngine::LogEntry& entry) {
            if (entry.level == SDEngine::LogLevel::Error && entry.category == "Particles")
            {
                ++count;
            }
        });
        fixture.RunFrames(100);
        SDEngine::RemoveLogSink(handle);
        return count;
    };
    ParticleSystem velocity = MakeSystem();
    SetVelocity(velocity, {1.0f, 1.0f, 1.0f}, ParticleSimulationSpace::Local);
    velocity.velocity_over_lifetime_y = MakeLine(1.0f);

    SUBCASE("velocity")
    {
        ParticleFixture fixture;
        fixture.Add(1, velocity);
        fixture.Add(2, velocity).Add(EntityInfo{.name = "Smoke"});
        CHECK(count_errors(fixture) == 2);
    }
    SUBCASE("force")
    {
        ParticleSystem force = MakeSystem();
        SetForce(force, {1.0f, 1.0f, 1.0f}, ParticleSimulationSpace::Local);
        force.force_over_lifetime_y = MakeLine(1.0f);
        ParticleFixture fixture;
        fixture.Add(1, force);
        CHECK(count_errors(fixture) == 0);
    }
    SUBCASE("disabled")
    {
        velocity.velocity_over_lifetime_enabled = false;
        ParticleFixture fixture;
        fixture.Add(1, velocity);
        CHECK(count_errors(fixture) == 0);
    }
}

TEST_CASE("ParticleForces: the value space")
{
    struct Row
    {
        ParticleSimulationSpace value_space;
        ParticleSimulationSpace simulation_space;
        Vector3 expected;
    };
    const std::array<Row, 4> rows = {
        {{ParticleSimulationSpace::Local, ParticleSimulationSpace::Local, {1.0f, 0.0f, 0.0f}},
         {ParticleSimulationSpace::Local, ParticleSimulationSpace::World, {0.0f, 0.0f, -2.0f}},
         {ParticleSimulationSpace::World, ParticleSimulationSpace::Local, {0.0f, 0.0f, 0.5f}},
         {ParticleSimulationSpace::World, ParticleSimulationSpace::World, {2.0f, 0.0f, 0.0f}}}};
    for (const Row& row : rows)
    {
        CAPTURE(static_cast<int>(row.value_space));
        CAPTURE(static_cast<int>(row.simulation_space));
        ParticleSystem velocity = MakeOneParticleSystem();
        velocity.simulation_space = row.simulation_space;
        ParticleSystem force = velocity;
        SetVelocity(velocity, {1.0f, 0.0f, 0.0f}, row.value_space);
        SetForce(force, {1.0f, 0.0f, 0.0f}, row.value_space);
        const Transform transform{.local_rotation = TURN_Y, .local_scale = {2.0f, 3.0f, 4.0f}};
        ParticleFixture fixture;
        const Entity moved = fixture.Add(1, velocity, transform);
        const Entity pushed = fixture.Add(2, force, transform);
        fixture.Run(0.0f);
        fixture.RunFrames(FRAMES_PER_SECOND);
        REQUIRE(fixture.Count(moved) == 1);
        REQUIRE(fixture.Count(pushed) == 1);
        CheckNear(fixture.Particles(moved)[0].position, row.expected);
        CheckNear(fixture.Particles(pushed)[0].velocity, row.expected);
    }
}

TEST_CASE("ParticleForces: the scaling mode")
{
    struct Row
    {
        ParticleScalingMode mode;
        float expected;
    };
    constexpr std::array<Row, 3> ROWS = {{{ParticleScalingMode::Hierarchy, 6.0f},
                                          {ParticleScalingMode::Local, 2.0f},
                                          {ParticleScalingMode::Shape, 1.0f}}};
    for (const Row& row : ROWS)
    {
        CAPTURE(static_cast<int>(row.mode));
        ParticleSystem velocity = MakeOneParticleSystem();
        velocity.scaling_mode = row.mode;
        velocity.simulation_space = ParticleSimulationSpace::World;
        ParticleSystem force = velocity;
        SetVelocity(velocity, {1.0f, 0.0f, 0.0f}, ParticleSimulationSpace::Local);
        SetForce(force, {1.0f, 0.0f, 0.0f}, ParticleSimulationSpace::Local);
        ParticleFixture fixture;
        const Entity parent = *fixture.scene.CreateEntity(TestGuid(1));
        parent.Add(Transform{.local_scale = {3.0f, 3.0f, 3.0f}});
        const Transform transform{.local_scale = {2.0f, 2.0f, 2.0f}};
        const Entity moved = fixture.Add(2, velocity, transform);
        const Entity pushed = fixture.Add(3, force, transform);
        REQUIRE(fixture.scene.SetParent(moved, parent, 0).has_value());
        REQUIRE(fixture.scene.SetParent(pushed, parent, 1).has_value());
        fixture.Run(0.0f);
        fixture.RunFrames(FRAMES_PER_SECOND);
        REQUIRE(fixture.Count(moved) == 1);
        REQUIRE(fixture.Count(pushed) == 1);
        CheckNear(fixture.Particles(moved)[0].position, {row.expected, 0.0f, 0.0f});
        CheckNear(fixture.Particles(pushed)[0].velocity, {row.expected, 0.0f, 0.0f});
    }
}

TEST_CASE("ParticleForces: a zero scale axis")
{
    struct Row
    {
        Quaternion rotation;
        Vector3 expected;
    };
    const std::array<Row, 2> rows = {{{Quaternion{}, {1.0f, 1.0f, 0.0f}}, {TURN_Y, {0.0f, 1.0f, 0.0f}}}};
    for (const Row& row : rows)
    {
        CAPTURE(row.rotation.y);
        ParticleSystem velocity = MakeOneParticleSystem();
        velocity.scaling_mode = ParticleScalingMode::Hierarchy;
        ParticleSystem force = velocity;
        SetVelocity(velocity, {1.0f, 1.0f, 1.0f}, ParticleSimulationSpace::World);
        SetForce(force, {1.0f, 1.0f, 1.0f}, ParticleSimulationSpace::World);
        const Transform transform{.local_rotation = row.rotation, .local_scale = {2.0f, 3.0f, 0.0f}};
        ParticleFixture fixture;
        const Entity moved = fixture.Add(1, velocity, transform);
        const Entity pushed = fixture.Add(2, force, transform);
        fixture.Run(0.0f);
        fixture.RunFrames(FRAMES_PER_SECOND);
        REQUIRE(fixture.Count(moved) == 1);
        REQUIRE(fixture.Count(pushed) == 1);
        // 有限でない値は、差の比較で落ちる。
        CheckNear(fixture.Particles(moved)[0].position, row.expected);
        CheckNear(fixture.Particles(pushed)[0].velocity, row.expected);
    }
}

TEST_CASE("ParticleForces: a steady state does not allocate")
{
    ParticleFixture fixture;
    for (uint32_t id = 1; id <= 4; ++id)
    {
        ParticleSystem system = MakeSystem();
        system.start_lifetime = MakeConstant(1.0f);
        system.velocity_over_lifetime_enabled = true;
        system.velocity_over_lifetime_x = MakeLine(1.0f);
        system.velocity_over_lifetime_y = MakeLine(2.0f);
        // 1 つは、決め方が違う組。エラーは初めのフレームだけで出る。
        system.velocity_over_lifetime_z = id == 1 ? MakeConstant(1.0f) : MakeLine(3.0f);
        system.force_over_lifetime_enabled = true;
        system.force_over_lifetime_randomized = true;
        system.force_over_lifetime_x = MakeTwoConstants(-1.0f, 1.0f);
        system.force_over_lifetime_y = MakeLine(1.0f);
        system.force_over_lifetime_z = MakeConstant(1.0f);
        system.limit_velocity_over_lifetime_enabled = true;
        system.limit_velocity_speed = MakeLine(1.0f);
        system.limit_velocity_dampen = 0.5f;
        system.limit_velocity_drag = MakeLine(1.0f);
        fixture.Add(id, system);
    }
    fixture.RunFrames(60);
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    fixture.RunFrames(100);
    const uint64_t after = SDEngine::Tests::GetThreadAllocationCount();
    INFO("allocations in 100 frames: " << (after - before));
#ifdef NDEBUG
    CHECK(after - before == 0);
#endif
    CHECK(fixture.Count(*fixture.scene.FindEntity(TestGuid(1))) > 0);
}
