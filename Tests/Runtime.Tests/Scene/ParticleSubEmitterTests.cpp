#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "Core/SrgbConversion.h"
#include "Scene/ParticleCollisionTestHelpers.h"
#include "Scene/Particles/ParticleControl.h"
#include "Scene/Particles/ParticleLimits.h"
#include "Scene/Particles/ParticlePreview.h"
#include "Scene/Particles/ParticleRandom.h"
#include "Scene/Particles/ParticleSubEmission.h"

// 粒の誕生、当たり、消滅で、ほかの Particle System の粒を出す。
namespace
{
    using SDEngine::Matrix4x4;
    using SDEngine::Quaternion;
    using SDEngine::Vector3;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::Particle;
    using SDEngine::Scene::ParticleControl;
    using SDEngine::Scene::ParticlePlayState;
    using SDEngine::Scene::ParticleStopAction;
    using SDEngine::Scene::ParticleSubEmitter;
    using SDEngine::Scene::ParticleSystem;
    using SDEngine::Scene::ParticleTargets;
    using SDEngine::Scene::Transform;
    using SDEngine::Tests::AxisAngle;
    using SDEngine::Tests::CheckClose;
    using SDEngine::Tests::MakeBurst;
    using SDEngine::Tests::MakeConstant;
    using SDEngine::Tests::MakeLine;
    using SDEngine::Tests::MakeSystem;
    using SDEngine::Tests::PARTICLE_FRAME_SECONDS;
    using Space = SDEngine::Scene::ParticleSimulationSpace;
    using Type = SDEngine::Scene::ParticleSubEmitterType;

    constexpr float TOLERANCE = 0.001f;
    constexpr Type ALL_TYPES[] = {Type::Birth, Type::Collision, Type::Death};

    [[nodiscard]] bool IsClose(float value, float expected, float tolerance = TOLERANCE)
    {
        return std::abs(value - expected) <= tolerance;
    }

    [[nodiscard]] bool IsWithinOne(size_t value, size_t expected)
    {
        return value + 1 >= expected && value <= expected + 1;
    }

    // 自分では出さず、+Z へ速さ 1 で動く粒。
    [[nodiscard]] ParticleSystem MakeParent()
    {
        ParticleSystem system = MakeSystem();
        system.rate_over_time = MakeConstant(0.0f);
        system.start_speed = MakeConstant(1.0f);
        system.start_lifetime = MakeConstant(1.0f);
        system.start_size = MakeConstant(0.0f);
        return system;
    }

    [[nodiscard]] ParticleSystem MakeChild(float rate, std::vector<SDEngine::Scene::ParticleBurst> bursts = {})
    {
        ParticleSystem system = MakeSystem();
        system.simulation_space = Space::World;
        system.rate_over_time = MakeConstant(rate);
        system.bursts = std::move(bursts);
        return system;
    }

    [[nodiscard]] Transform At(const Vector3& position, const Quaternion& rotation = {},
                               const Vector3& scale = {1.0f, 1.0f, 1.0f})
    {
        return {.local_position = position, .local_rotation = rotation, .local_scale = scale};
    }

    class WarningLog
    {
      public:
        WarningLog()
        {
            this->handle = SDEngine::AddLogSink([this](const SDEngine::LogEntry& entry) {
                if (entry.category == "Particles" && entry.level == SDEngine::LogLevel::Warning)
                {
                    this->messages.push_back(entry.message);
                }
            });
        }

        ~WarningLog()
        {
            SDEngine::RemoveLogSink(this->handle);
        }

        WarningLog(const WarningLog&) = delete;
        WarningLog& operator=(const WarningLog&) = delete;

        [[nodiscard]] size_t Count(std::string_view text) const
        {
            return static_cast<size_t>(std::ranges::count_if(
                this->messages, [text](const std::string& message) { return message.contains(text); }));
        }

        std::vector<std::string> messages;

      private:
        SDEngine::LogSinkHandle handle{};
    };

    struct SubFixture : SDEngine::Tests::ParticleFixture
    {
        Entity AddChild(const ParticleSystem& system, const Transform& transform = At({10.0f, 0.0f, 0.0f}))
        {
            this->child = this->Add(this->next_id++, system, transform);
            return *this->child;
        }

        // child を指す行を 1 つ持つ親を足す。
        Entity AddParent(ParticleSystem system, Type type, const Transform& transform = {})
        {
            system.sub_emitters_enabled = true;
            system.sub_emitters.push_back({.system = {this->child->GetGuid()}, .type = type});
            this->parent = this->Add(this->next_id++, system, transform);
            return *this->parent;
        }

        SDEngine::Guid AddPlane(const Vector3& point, const Quaternion& rotation)
        {
            Entity plane = *this->scene.CreateEntity(SDEngine::Tests::TestGuid(this->next_id++));
            plane.Add(At(point, rotation));
            return plane.GetGuid();
        }

        // +Z へ進む粒が当たる、点 (0, 0, z) を通る面。
        void AddWall(ParticleSystem& system, float z)
        {
            system.collision_enabled = true;
            system.collision_planes = {{this->AddPlane({0.0f, 0.0f, z}, AxisAngle({1.0f, 0.0f, 0.0f}, -90.0f))}};
        }

        ParticleControl Control(Entity entity)
        {
            return {this->scene, entity};
        }

        ParticleControl Parent()
        {
            return this->Control(*this->parent);
        }

        ParticleControl Child()
        {
            return this->Control(*this->child);
        }

        [[nodiscard]] std::vector<Particle> ChildParticles()
        {
            return this->Particles(*this->child);
        }

        [[nodiscard]] size_t ChildCount()
        {
            return this->Count(*this->child);
        }

        uint32_t next_id = 1;
        std::optional<Entity> parent;
        std::optional<Entity> child;
    };

    void SetName(Entity entity, const std::string& name)
    {
        entity.Add(SDEngine::Scene::EntityInfo{.name = name});
    }

    [[nodiscard]] bool IsSame(const std::vector<Particle>& left, const std::vector<Particle>& right)
    {
        return std::ranges::equal(left, right, [](const Particle& a, const Particle& b) {
            return std::memcmp(&a.position, &b.position, sizeof(a.position)) == 0 &&
                   std::memcmp(&a.age, &b.age, sizeof(a.age)) == 0;
        });
    }

    // 2 枚の面の間を、1000 個の粒が往復する。当たりごとに出した粒の、X の集まり。
    [[nodiscard]] std::vector<std::set<int>> RunHits(float emit_probability, float burst_probability)
    {
        SubFixture fixture;
        ParticleSystem child = MakeChild(0.0f, {MakeBurst(0.0f, 1.0f)});
        child.bursts.front().probability = burst_probability;
        child.max_particles = 3000;
        fixture.AddChild(child);
        ParticleSystem parent = MakeParent();
        parent.simulation_space = Space::World;
        parent.collision_enabled = true;
        parent.collision_planes = {{fixture.AddPlane({}, {})},
                                   {fixture.AddPlane({0.0f, 1.0f, 0.0f}, AxisAngle({1.0f, 0.0f, 0.0f}, 180.0f))}};
        const Entity entity = fixture.AddParent(parent, Type::Collision);
        fixture.parent->Get<ParticleSystem>().sub_emitters[0].emit_probability = emit_probability;
        std::vector<Particle> particles;
        for (uint32_t i = 0; i < 1000; ++i)
        {
            particles.push_back({.position = {static_cast<float>(i), 0.55f, 0.0f},
                                 .velocity = {0.0f, -5.0f, 0.0f},
                                 .lifetime = 1.0f,
                                 .start_size = 0.0f,
                                 .seed = i});
        }
        fixture.Control(entity).SetParticles(particles);

        std::vector<std::set<int>> hits;
        size_t previous = 0;
        for (int frame = 0; frame < 30; ++frame)
        {
            fixture.Run();
            const std::vector<Particle> now = fixture.ChildParticles();
            if (now.size() > previous)
            {
                std::set<int>& added = hits.emplace_back();
                for (size_t i = previous; i < now.size(); ++i)
                {
                    added.insert(static_cast<int>(std::lround(now[i].position.x)));
                }
            }
            previous = now.size();
        }
        return hits;
    }
}

TEST_CASE("ParticleSubEmitter: birth")
{
    SubFixture fixture;
    fixture.AddChild(MakeChild(50.0f));
    fixture.AddParent(MakeParent(), Type::Birth);
    fixture.Parent().Emit(1);
    fixture.RunFrames(25);
    const std::vector<Particle> particles = fixture.ChildParticles();
    CHECK(IsWithinOne(particles.size(), 25));
    for (const Particle& particle : particles)
    {
        CheckClose(particle.position, {0.0f, 0.0f, 0.5f - particle.age}, TOLERANCE);
    }
}

TEST_CASE("ParticleSubEmitter: birth bursts")
{
    for (const int frames_before : {0, 1})
    {
        CAPTURE(frames_before);
        SubFixture fixture;
        fixture.AddChild(MakeChild(0.0f, {MakeBurst(0.0f, 3.0f), MakeBurst(0.1f, 5.0f)}));
        fixture.AddParent(MakeParent(), Type::Birth);
        fixture.RunFrames(frames_before);
        fixture.Parent().Emit(1);
        CHECK(fixture.ChildCount() == 0);
        fixture.Run();
        CHECK(fixture.ChildCount() == 3);
        fixture.RunFrames(5);
        CHECK(fixture.ChildCount() == 8);
    }
}

TEST_CASE("ParticleSubEmitter: rows change while particles live")
{
    SubFixture fixture;
    fixture.AddChild(MakeChild(0.0f, {MakeBurst(0.0f, 3.0f), MakeBurst(0.15f, 5.0f)}));
    // 登録が無いあいだ、子が自分で出さないようにする。
    fixture.child->Get<ParticleSystem>().play_on_awake = false;
    ParticleSystem system = MakeParent();
    system.start_lifetime = MakeConstant(5.0f);
    fixture.AddParent(system, Type::Birth);
    fixture.parent->Get<ParticleSystem>().sub_emitters_enabled = false;
    fixture.Parent().Emit(1);
    fixture.RunFrames(5);
    fixture.parent->Get<ParticleSystem>().sub_emitters_enabled = true;
    fixture.RunFrames(10);
    CHECK(fixture.ChildCount() == 5);
    fixture.parent->Get<ParticleSystem>().sub_emitters.clear();
    fixture.RunFrames(10);
    CHECK(fixture.ChildCount() == 5);
}

TEST_CASE("ParticleSubEmitter: written particles")
{
    SubFixture fixture;
    fixture.AddChild(MakeChild(75.0f, {MakeBurst(0.0f, 10.0f)}));
    ParticleSystem system = MakeParent();
    system.start_lifetime = MakeConstant(5.0f);
    const Entity parent = fixture.AddParent(system, Type::Birth);
    fixture.Parent().Emit(2);
    fixture.RunFrames(5);
    CHECK(fixture.ChildCount() == 34);

    std::vector<Particle> written = fixture.Particles(parent);
    for (const uint32_t seed : {11u, 12u, 13u})
    {
        written.push_back({.age = 0.5f, .lifetime = 5.0f, .seed = seed});
    }
    fixture.Parent().SetParticles(written);
    fixture.RunFrames(10);
    CHECK(fixture.ChildCount() == 109);

    written = fixture.Particles(parent);
    REQUIRE(written.size() == 5);
    fixture.Parent().SetParticles(std::span(written).subspan(3, 1));
    fixture.RunFrames(10);
    CHECK(fixture.ChildCount() == 124);

    for (int i = 0; i < 10; ++i)
    {
        written = fixture.Particles(parent);
        fixture.Parent().SetParticles(written);
        fixture.Run();
    }
    CHECK(fixture.ChildCount() == 139);
    fixture.Parent().Clear();
    fixture.Run();
    CHECK(fixture.ChildCount() == 139);
}

TEST_CASE("ParticleSubEmitter: birth stops with the parent")
{
    SubFixture fixture;
    fixture.AddChild(MakeChild(100.0f));
    ParticleSystem system = MakeParent();
    system.start_lifetime = MakeConstant(0.115f);
    fixture.AddParent(system, Type::Birth);
    fixture.Parent().Emit(1);
    fixture.RunFrames(6);
    const std::vector<Particle> particles = fixture.ChildParticles();
    REQUIRE(particles.size() == 11);
    CHECK(IsClose(particles.back().position.z, 0.11f));
    CHECK(IsClose(particles.back().age, 0.01f));
    fixture.RunFrames(44);
    CHECK(fixture.ChildCount() == 11);
}

TEST_CASE("ParticleSubEmitter: long frames")
{
    struct Expected
    {
        float age;
        float z;
    };
    struct LongFrameCase
    {
        Type type;
        float speed;
        std::vector<Expected> expected;
    };
    const LongFrameCase cases[] = {{Type::Birth, 1.0f, {{0.06f, 0.16f}, {0.02f, 0.12f}}},
                                   {Type::Death, 1.0f, {{0.025f, 0.125f}}},
                                   {Type::Collision, 1.0f, {{0.05f, -0.07f}}},
                                   {Type::Birth, 2.0f, {{0.12f, 0.28f}, {0.04f, 0.16f}}},
                                   {Type::Death, 2.0f, {{0.05f, 0.175f}}},
                                   {Type::Collision, 2.0f, {{0.1f, -0.17f}}}};
    for (const LongFrameCase& item : cases)
    {
        CAPTURE(static_cast<int>(item.type));
        CAPTURE(item.speed);
        SubFixture fixture;
        ParticleSystem child = item.type == Type::Birth ? MakeChild(25.0f) : MakeChild(0.0f, {MakeBurst(0.0f, 1.0f)});
        child.start_speed = MakeConstant(2.0f);
        child.simulation_speed = item.speed;
        fixture.AddChild(child);
        ParticleSystem parent = MakeParent();
        if (item.type == Type::Death)
        {
            parent.start_lifetime = MakeConstant(0.06f);
        }
        if (item.type == Type::Collision)
        {
            fixture.AddWall(parent, 0.04f);
        }
        fixture.AddParent(parent, item.type);
        fixture.Parent().Emit(1);
        fixture.Run(0.1f);
        const std::vector<Particle> particles = fixture.ChildParticles();
        REQUIRE(particles.size() == item.expected.size());
        for (size_t i = 0; i < particles.size(); ++i)
        {
            CHECK(IsClose(particles[i].age, item.expected[i].age));
            CheckClose(particles[i].position, {0.0f, 0.0f, item.expected[i].z}, TOLERANCE);
        }
    }
}

TEST_CASE("ParticleSubEmitter: emission off")
{
    for (const Type type : ALL_TYPES)
    {
        CAPTURE(static_cast<int>(type));
        std::vector<size_t> counts[2];
        for (const bool is_enabled : {false, true})
        {
            SubFixture fixture;
            ParticleSystem child = MakeChild(50.0f, {MakeBurst(0.0f, 4.0f)});
            child.emission_enabled = is_enabled;
            fixture.AddChild(child);
            ParticleSystem parent = MakeParent();
            if (type == Type::Death)
            {
                parent.start_lifetime = MakeConstant(0.11f);
            }
            if (type == Type::Collision)
            {
                fixture.AddWall(parent, 0.05f);
            }
            fixture.AddParent(parent, type);
            fixture.Parent().Emit(1);
            for (int frame = 0; frame < 10; ++frame)
            {
                fixture.Run();
                counts[is_enabled ? 1 : 0].push_back(fixture.ChildCount());
            }
        }
        CHECK(counts[0] == counts[1]);
        CHECK(counts[0].back() >= 4);
        if (type == Type::Birth)
        {
            CHECK(counts[0].front() >= 4);
            CHECK(counts[0].back() > 10);
        }
    }
}

TEST_CASE("ParticleSubEmitter: birth and looping")
{
    const auto run = [](bool is_looping, float duration) {
        SubFixture fixture;
        ParticleSystem child = MakeChild(50.0f, {MakeBurst(0.0f, 1.0f)});
        child.looping = is_looping;
        child.duration = duration;
        fixture.AddChild(child);
        fixture.AddParent(MakeParent(), Type::Birth);
        fixture.Parent().Emit(1);
        fixture.RunFrames(60);
        return fixture.ChildCount();
    };
    CHECK(run(false, 0.2f) == 10);
    CHECK(run(false, 0.21f) == 11);
    CHECK(IsWithinOne(run(true, 0.2f), 51));
}

TEST_CASE("ParticleSubEmitter: birth over distance")
{
    SubFixture fixture;
    ParticleSystem child = MakeChild(0.0f);
    child.rate_over_distance = MakeConstant(55.0f);
    fixture.AddChild(child);
    ParticleSystem parent = MakeParent();
    parent.start_speed = MakeConstant(2.0f);
    parent.start_lifetime = MakeConstant(0.115f);
    fixture.AddParent(parent, Type::Birth);
    fixture.Parent().Emit(1);
    fixture.RunFrames(6);
    const std::vector<Particle> particles = fixture.ChildParticles();
    REQUIRE(particles.size() == 12);
    for (size_t i = 0; i < particles.size(); ++i)
    {
        CHECK(IsClose(particles[i].position.z, static_cast<float>(i + 1) / 55.0f));
    }
    fixture.RunFrames(44);
    CHECK(fixture.ChildCount() == 12);
}

TEST_CASE("ParticleSubEmitter: birth and start delay")
{
    ParticleSystem parent = MakeParent();
    parent.start_lifetime = MakeConstant(5.0f);
    SUBCASE("from the start")
    {
        SubFixture fixture;
        ParticleSystem child = MakeChild(0.0f, {MakeBurst(0.0f, 3.0f)});
        child.start_delay = MakeConstant(0.05f);
        fixture.AddChild(child);
        fixture.AddParent(parent, Type::Birth);
        fixture.Parent().Emit(1);
        fixture.RunFrames(2);
        CHECK(fixture.ChildCount() == 0);
        fixture.Run();
        REQUIRE(fixture.ChildCount() == 3);
        CHECK(IsClose(fixture.ChildParticles().front().position.z, 0.05f));
    }
    SUBCASE("from the middle")
    {
        const auto run = [&parent](float delay, float second_time, std::vector<size_t> expected) {
            SubFixture fixture;
            ParticleSystem child = MakeChild(0.0f, {MakeBurst(0.0f, 3.0f), MakeBurst(second_time, 5.0f)});
            child.start_delay = MakeConstant(delay);
            child.play_on_awake = false;
            fixture.AddChild(child);
            fixture.AddParent(parent, Type::Birth);
            fixture.parent->Get<ParticleSystem>().sub_emitters_enabled = false;
            fixture.Parent().Emit(1);
            fixture.RunFrames(5);
            fixture.parent->Get<ParticleSystem>().sub_emitters_enabled = true;
            for (const size_t count : expected)
            {
                fixture.Run();
                CHECK(fixture.ChildCount() == count);
            }
            return fixture.ChildParticles();
        };
        std::vector<Particle> particles = run(0.15f, 0.035f, {0, 0, 3, 3, 8});
        REQUIRE(particles.size() == 8);
        CHECK(IsClose(particles[0].position.z, 0.15f));
        CHECK(IsClose(particles[7].position.z, 0.185f));
        particles = run(0.05f, 0.075f, {0, 5});
        REQUIRE(particles.size() == 5);
        CHECK(IsClose(particles[0].position.z, 0.125f));
    }
}

TEST_CASE("ParticleSubEmitter: start curves use the parent's lifetime")
{
    const auto run = [](Type type, float rate, float lifetime, int frames) {
        SubFixture fixture;
        ParticleSystem child = type == Type::Birth ? MakeChild(rate) : MakeChild(0.0f, {MakeBurst(0.0f, 1.0f)});
        child.start_size = MakeLine(1.0f);
        fixture.AddChild(child);
        ParticleSystem parent = MakeParent();
        parent.start_lifetime = MakeConstant(lifetime);
        if (type == Type::Collision)
        {
            fixture.AddWall(parent, 0.25f);
        }
        fixture.AddParent(parent, type);
        fixture.Parent().Emit(1);
        fixture.RunFrames(frames);
        return fixture.ChildParticles();
    };
    std::vector<Particle> particles = run(Type::Birth, 40.0f, 1.0f, 26);
    REQUIRE(particles.size() == 20);
    for (size_t i = 0; i < particles.size(); ++i)
    {
        CHECK(IsClose(particles[i].start_size, static_cast<float>(i + 1) * 0.025f));
    }
    particles = run(Type::Death, 0.0f, 0.11f, 6);
    REQUIRE(particles.size() == 1);
    CHECK(IsClose(particles[0].start_size, 1.0f));
    particles = run(Type::Collision, 0.0f, 1.0f, 13);
    REQUIRE(particles.size() == 1);
    CHECK(IsClose(particles[0].start_size, 0.26f));
}

TEST_CASE("ParticleSubEmitter: collision")
{
    SubFixture fixture;
    fixture.AddChild(MakeChild(0.0f, {MakeBurst(5.0f, 3.0f), MakeBurst(0.0f, 7.0f)}));
    ParticleSystem system = MakeParent();
    system.simulation_space = Space::World;
    system.collision_enabled = true;
    system.collision_planes = {{fixture.AddPlane({}, {})}};
    const Entity parent = fixture.AddParent(system, Type::Collision);
    const Particle particle{.position = {0.0f, 0.3f, 0.0f}, .velocity = {0.0f, -4.0f, 0.0f}, .lifetime = 5.0f};
    fixture.Parent().SetParticles(std::span(&particle, 1));
    while (fixture.Particles(parent).front().velocity.y < 0.0f)
    {
        CHECK(fixture.ChildCount() == 0);
        fixture.Run();
        REQUIRE(fixture.Particles(parent).size() == 1);
    }
    const std::vector<Particle> particles = fixture.ChildParticles();
    REQUIRE(particles.size() == 3);
    CHECK(particles[0].age == 0.0f);
    CHECK(fixture.Particles(parent).front().position.y > 0.01f);
    CheckClose(particles[0].position, fixture.Particles(parent).front().position, 0.00001f);
    fixture.Run();
    CHECK(fixture.ChildCount() == 3);
}

TEST_CASE("ParticleSubEmitter: death")
{
    SubFixture fixture;
    fixture.AddChild(MakeChild(0.0f, {MakeBurst(0.0f, 4.0f)}));
    ParticleSystem system = MakeParent();
    system.start_lifetime = MakeConstant(0.11f);
    fixture.AddParent(system, Type::Death);
    fixture.Parent().Emit(1);
    fixture.RunFrames(5);
    CHECK(fixture.ChildCount() == 0);
    fixture.Run();
    const std::vector<Particle> particles = fixture.ChildParticles();
    REQUIRE(particles.size() == 4);
    CheckClose(particles[0].position, {0.0f, 0.0f, 0.12f}, 0.0001f);
    CHECK(particles[0].age == 0.0f);
}

TEST_CASE("ParticleSubEmitter: death by lifetime loss")
{
    SubFixture fixture;
    fixture.AddChild(MakeChild(0.0f, {MakeBurst(0.0f, 4.0f)}));
    ParticleSystem system = MakeParent();
    fixture.AddWall(system, 0.05f);
    system.collision_lifetime_loss = MakeConstant(1.0f);
    fixture.AddParent(system, Type::Death);
    fixture.Parent().Emit(1);
    fixture.Run();
    fixture.Parent().Clear();
    fixture.RunFrames(5);
    CHECK(fixture.ChildCount() == 0);
    fixture.Parent().Emit(1);
    fixture.RunFrames(3);
    CHECK(fixture.ChildCount() == 0);
    fixture.Run();
    CHECK(fixture.ChildCount() == 4);
}

TEST_CASE("ParticleSubEmitter: local space")
{
    const Transform parent_transform = At({1.0f, 2.0f, 3.0f}, AxisAngle({0.0f, 1.0f, 0.0f}, 90.0f), {2.0f, 3.0f, 4.0f});
    const Quaternion child_rotation = AxisAngle({1.0f, 0.0f, 0.0f}, 90.0f);
    struct LocalCase
    {
        Vector3 scale;
        Vector3 position;
        Vector3 velocity;
    };
    for (const LocalCase& item : {LocalCase{{2.0f, 4.0f, 5.0f}, {-2.26f, 0.25f, -1.0f}, {0.0f, 0.0f, -1.0f}},
                                  LocalCase{{2.0f, 0.0f, 5.0f}, {-2.26f, 0.0f, -1.0f}, {0.0f, 0.0f, -1.0f}}})
    {
        SubFixture fixture;
        ParticleSystem child = MakeChild(0.0f, {MakeBurst(0.0f, 1.0f)});
        child.simulation_space = Space::Local;
        child.start_speed = MakeConstant(1.0f);
        fixture.AddChild(child, At({10.0f, 0.0f, 0.0f}, child_rotation, item.scale));
        fixture.AddParent(MakeParent(), Type::Death, parent_transform);
        const Particle particle{.position = {1.0f, 1.0f, 1.0f}, .velocity = {0.0f, 0.0f, 1.0f}, .lifetime = 0.11f};
        fixture.Parent().SetParticles(std::span(&particle, 1));
        fixture.RunFrames(6);
        const std::vector<Particle> particles = fixture.ChildParticles();
        REQUIRE(particles.size() == 1);
        CheckClose(particles[0].position, item.position, TOLERANCE);
        CheckClose(particles[0].velocity, item.velocity, TOLERANCE);
    }

    SubFixture fixture;
    fixture.AddChild(MakeChild(80.0f), At({10.0f, 0.0f, 0.0f}, child_rotation));
    fixture.AddParent(MakeParent(), Type::Birth, parent_transform);
    const Particle particle{.position = {1.0f, 1.0f, 1.0f}, .lifetime = 5.0f};
    fixture.Parent().SetParticles(std::span(&particle, 1));
    fixture.Run();
    REQUIRE(fixture.ChildCount() == 1);
    CheckClose(fixture.ChildParticles()[0].position, {5.0f, 5.0f, 1.0f}, TOLERANCE);
    fixture.parent->Get<Transform>().local_position.x += 0.2f;
    fixture.Run();
    REQUIRE(fixture.ChildCount() == 3);
    CheckClose(fixture.ChildParticles()[1].position, {5.05f, 5.0f, 1.0f}, TOLERANCE);
    CheckClose(fixture.ChildParticles()[2].position, {5.175f, 5.0f, 1.0f}, TOLERANCE);
}

TEST_CASE("ParticleSubEmitter: a target that has not started")
{
    SubFixture fixture;
    ParticleSystem child = MakeChild(50.0f, {MakeBurst(0.0f, 4.0f)});
    child.play_on_awake = false;
    child.random_seed = 7;
    child.prewarm = true;
    fixture.AddChild(child);
    ParticleSystem parent = MakeParent();
    parent.start_lifetime = MakeConstant(0.11f);
    fixture.AddParent(parent, Type::Death);
    fixture.Parent().Emit(1);
    fixture.RunFrames(6);
    const std::vector<Particle> particles = fixture.ChildParticles();
    REQUIRE(particles.size() == 4);
    for (uint32_t i = 0; i < 4; ++i)
    {
        CHECK(particles[i].seed == SDEngine::Scene::MakeParticleSeed(7, i));
    }
    CHECK(fixture.Child().IsPlaying());
    CHECK_FALSE(fixture.Child().IsEmitting());
    fixture.Child().Emit(2);
    CHECK(fixture.ChildCount() == 6);
    fixture.Child().Play();
    fixture.Run();
    CHECK(fixture.ChildCount() == 6);
}

TEST_CASE("ParticleSubEmitter: too many requests")
{
    SubFixture fixture;
    ParticleSystem child = MakeChild(0.0f, {MakeBurst(0.0f, 1.0f)});
    child.max_particles = 200000;
    SetName(fixture.AddChild(child), "Target");
    ParticleSystem system = MakeParent();
    system.start_lifetime = MakeConstant(0.01f);
    system.max_particles = 70000;
    const Entity a = fixture.AddParent(system, Type::Death);
    const Entity b = fixture.AddParent(system, Type::Death);
    SetName(a, "ParentA");
    SetName(b, "ParentB");
    const WarningLog log;
    for (const size_t expected : {65536u, 131072u})
    {
        fixture.Control(a).Emit(10);
        fixture.Control(b).Emit(70000);
        fixture.Run();
        CHECK(fixture.ChildCount() == expected);
    }
    CHECK(log.messages.size() == 1);
    CHECK(log.Count("ParentB") == 1);
}

// 入りきらない数まで頼むと、寿命を引き継いで 0 になった粒では、その数だけ空回りする。
TEST_CASE("ParticleSubEmitter: a huge burst is limited by Max Particles")
{
    namespace Scene = SDEngine::Scene;
    ParticleSystem child = MakeChild(0.0f, {MakeBurst(0.0f, 4.0e9f)});
    child.max_particles = 5;
    for (const Type type : ALL_TYPES)
    {
        CAPTURE(static_cast<int>(type));
        const ParticleSubEmitter settings{.type = type, .inherit_lifetime = true};
        const Scene::ParticleSubTarget target{.system = &child, .settings = &settings};
        std::vector<Scene::ParticleSubSpawn> spawns;
        bool is_full = false;
        const Scene::ParticleSubOutput output{.targets = {&target, 1}, .spawns = &spawns, .is_full = &is_full};
        ParticleSystem parent = MakeParent();
        parent.collision_enabled = true;
        const Scene::ParticlePlane plane{.normal = {0.0f, 0.0f, -1.0f}};
        const Scene::ParticleCollider collider{.planes = {&plane, 1}};
        Scene::ParticleStep step{.delta_seconds = 0.02f};
        step.collider = &collider;
        step.sub_output = &output;
        Scene::ParticleSimulation simulation;
        simulation.Start(parent, 1, step, false);
        // 1 刻みで、面に当たるか、寿命が切れる。
        const Particle particle{.position = {0.0f, 0.0f, -0.01f},
                                .velocity = {0.0f, 0.0f, 1.0f},
                                .lifetime = type == Type::Death ? 0.01f : 1.0f};
        simulation.SetParticles({&particle, 1});
        simulation.Advance(parent, step);
        REQUIRE(spawns.size() == 1);
        CHECK(spawns[0].count == 5);
    }
}

TEST_CASE("ParticleSubEmitter: a registered system does not emit")
{
    SubFixture fixture;
    ParticleSystem child = MakeChild(50.0f);
    child.prewarm = true;
    fixture.AddChild(child);
    fixture.AddParent(MakeParent(), Type::Birth);
    fixture.RunFrames(10);
    CHECK(fixture.ChildCount() == 0);
    CHECK_FALSE(fixture.Child().IsPlaying());
    fixture.Child().Emit(2);
    fixture.Run();
    CHECK(fixture.ChildCount() == 2);
    fixture.parent->Get<ParticleSystem>().sub_emitters_enabled = false;
    fixture.RunFrames(2);
    CHECK(IsWithinOne(fixture.ChildCount(), 4));
    CHECK(fixture.Child().IsEmitting());
}

TEST_CASE("ParticleSubEmitter: play on a registered system")
{
    ParticleSystem child = MakeChild(50.0f);
    child.prewarm = true;
    SUBCASE("before the first update")
    {
        for (const bool play_on_awake : {true, false})
        {
            SubFixture fixture;
            child.play_on_awake = play_on_awake;
            fixture.AddChild(child);
            fixture.AddParent(MakeParent(), Type::Death);
            REQUIRE(fixture.scene.SetParent(*fixture.child, *fixture.parent, 0).has_value());
            CHECK(fixture.Child().GetParticleCount() == 0);
            fixture.Child().Play();
            CHECK(fixture.Child().GetParticleCount() == 0);
            fixture.RunFrames(10);
            CHECK(fixture.ChildCount() == 0);
            CHECK_FALSE(fixture.Child().IsEmitting());
        }
    }
    SUBCASE("emit before the first update")
    {
        SubFixture fixture;
        child.play_on_awake = false;
        fixture.AddChild(child);
        fixture.AddParent(MakeParent(), Type::Death);
        fixture.Child().Emit(2);
        fixture.RunFrames(10);
        REQUIRE(fixture.ChildCount() == 2);
        CHECK(IsClose(fixture.ChildParticles()[0].age, 0.2f));
        CHECK_FALSE(fixture.Child().IsEmitting());
    }
    SUBCASE("play the parent")
    {
        SubFixture fixture;
        child.bursts = {MakeBurst(0.0f, 4.0f)};
        fixture.AddChild(child);
        ParticleSystem parent = MakeParent();
        parent.start_lifetime = MakeConstant(0.11f);
        fixture.AddParent(parent, Type::Death);
        REQUIRE(fixture.scene.SetParent(*fixture.child, *fixture.parent, 0).has_value());
        fixture.Parent().Emit(1);
        fixture.RunFrames(6);
        CHECK(fixture.ChildCount() == 4);
        fixture.Parent().Play();
        fixture.RunFrames(10);
        CHECK(fixture.ChildCount() == 4);
        CHECK(fixture.Child().IsPlaying());
        CHECK_FALSE(fixture.Child().IsEmitting());
    }
    SUBCASE("without particles")
    {
        SubFixture fixture;
        fixture.AddChild(child);
        fixture.AddParent(MakeParent(), Type::Death);
        fixture.Run();
        fixture.Child().Play();
        fixture.RunFrames(10);
        CHECK(fixture.ChildCount() == 0);
        CHECK_FALSE(fixture.Child().IsPlaying());
        CHECK_FALSE(fixture.Child().IsEmitting());
    }
    SUBCASE("in the preview")
    {
        SubFixture fixture;
        fixture.AddChild(child);
        fixture.AddParent(MakeParent(), Type::Death);
        REQUIRE(fixture.scene.SetParent(*fixture.child, *fixture.parent, 0).has_value());
        SDEngine::Scene::ParticlePreview preview;
        const SDEngine::Guid selection[] = {fixture.child->GetGuid()};
        for (int i = 0; i < 10; ++i)
        {
            preview.Update(fixture.scene, selection, true, PARTICLE_FRAME_SECONDS);
        }
        CHECK(fixture.ChildCount() == 0);
        CHECK_FALSE(fixture.Row(*fixture.child)->simulation.IsEmitting());
    }
}

TEST_CASE("ParticleSubEmitter: a paused target")
{
    struct PauseCase
    {
        const char* name;
        Type type;
        bool pauses_parent;
        size_t after_pause;
        size_t after_play;
    };
    for (const PauseCase& item :
         {PauseCase{"birth", Type::Birth, false, 14, 24}, PauseCase{"collision", Type::Collision, false, 7, 7},
          PauseCase{"death", Type::Death, false, 7, 7}, PauseCase{"paused parent", Type::Birth, true, 4, 4}})
    {
        CAPTURE(item.name);
        SubFixture fixture;
        ParticleSystem child = item.type == Type::Birth ? MakeChild(50.0f) : MakeChild(0.0f, {MakeBurst(0.0f, 3.0f)});
        child.play_on_awake = false;
        child.start_speed = MakeConstant(1.0f);
        fixture.AddChild(child);
        ParticleSystem parent = MakeParent();
        parent.start_lifetime = MakeConstant(item.type == Type::Death ? 0.11f : 5.0f);
        if (item.type == Type::Collision)
        {
            fixture.AddWall(parent, 0.01f);
        }
        fixture.AddParent(parent, item.type);
        const auto check_count = [&fixture, &item](size_t expected) {
            const size_t count = fixture.ChildCount();
            CHECK((item.type == Type::Birth && !item.pauses_parent ? IsWithinOne(count, expected) : count == expected));
        };

        fixture.Child().Emit(4);
        fixture.Run();
        fixture.Child().Pause();
        CHECK_FALSE(fixture.Child().IsPlaying());
        fixture.Parent().Emit(1);
        if (item.pauses_parent)
        {
            fixture.Parent().Pause(ParticleTargets::SelfOnly);
        }
        for (int frame = 1; frame <= 10; ++frame)
        {
            fixture.Run();
            CHECK(fixture.Child().IsPlaying() == !item.pauses_parent);
            const float expected = item.pauses_parent ? 0.02f : 0.02f * static_cast<float>(frame + 1);
            CHECK(IsClose(fixture.ChildParticles()[3].age, expected));
        }
        check_count(item.after_pause);
        fixture.Child().Play();
        fixture.RunFrames(10);
        CHECK(fixture.Child().IsPlaying());
        check_count(item.after_play);
    }
}

TEST_CASE("ParticleSubEmitter: pairs made between updates")
{
    SubFixture fixture;
    ParticleSystem child = MakeChild(50.0f);
    child.prewarm = true;
    fixture.AddChild(child);
    fixture.AddParent(MakeParent(), Type::Birth);
    fixture.Run();

    const Entity first = fixture.AddChild(child);
    fixture.AddParent(MakeParent(), Type::Birth);
    fixture.Control(first).Play();
    CHECK(fixture.Count(first) == 0);
    const Entity second = fixture.AddChild(child);
    fixture.AddParent(MakeParent(), Type::Birth);
    CHECK(fixture.Control(second).GetParticleCount() == 0);
    fixture.Control(second).Play();
    CHECK(fixture.Count(second) == 0);
    fixture.RunFrames(10);
    for (const Entity& entity : {first, second})
    {
        CHECK(fixture.Count(entity) == 0);
        CHECK_FALSE(fixture.Control(entity).IsEmitting());
    }
}

TEST_CASE("ParticleSubEmitter: play after the registration is gone")
{
    SubFixture fixture;
    ParticleSystem child = MakeChild(75.0f);
    child.play_on_awake = false;
    fixture.AddChild(child);
    fixture.AddParent(MakeParent(), Type::Birth);
    fixture.Run();
    fixture.Child().Play();
    fixture.Run();
    CHECK(fixture.ChildCount() == 0);
    fixture.parent->Get<ParticleSystem>().sub_emitters_enabled = false;
    fixture.Child().Play();
    fixture.RunFrames(10);
    CHECK(IsWithinOne(fixture.ChildCount(), 15));
    CHECK(fixture.Child().IsEmitting());
}

TEST_CASE("ParticleSubEmitter: the registration is gone while particles live")
{
    for (const ParticleStopAction action : {ParticleStopAction::None, ParticleStopAction::Disable})
    {
        for (const bool disables_parent : {false, true})
        {
            CAPTURE(static_cast<int>(action));
            CAPTURE(disables_parent);
            SubFixture fixture;
            ParticleSystem child = MakeChild(0.0f, {MakeBurst(0.0f, 4.0f)});
            child.play_on_awake = false;
            child.start_lifetime = MakeConstant(0.11f);
            child.stop_action = action;
            fixture.AddChild(child);
            ParticleSystem parent = MakeParent();
            parent.start_lifetime = MakeConstant(0.11f);
            fixture.AddParent(parent, Type::Death);
            fixture.Parent().Emit(1);
            fixture.RunFrames(6);
            REQUIRE(fixture.ChildCount() == 4);
            ParticleSystem& system = fixture.parent->Get<ParticleSystem>();
            (disables_parent ? system.enabled : system.sub_emitters_enabled) = false;
            fixture.RunFrames(5);
            CHECK(fixture.ChildCount() == 4);
            CHECK(fixture.Child().IsPlaying());
            fixture.Run();
            CHECK(fixture.ChildCount() == 0);
            CHECK(SDEngine::Tests::IsActive(*fixture.child) == (action == ParticleStopAction::None));
            if (action == ParticleStopAction::None)
            {
                CHECK_FALSE(fixture.Child().IsPlaying());
                CHECK_FALSE(fixture.Child().IsAlive());
            }
        }
    }
}

TEST_CASE("ParticleSubEmitter: no stop action while registered")
{
    for (const ParticleStopAction action : {ParticleStopAction::Destroy, ParticleStopAction::Disable})
    {
        CAPTURE(static_cast<int>(action));
        SubFixture fixture;
        ParticleSystem child = MakeChild(0.0f, {MakeBurst(0.0f, 4.0f)});
        child.start_lifetime = MakeConstant(0.11f);
        child.stop_action = action;
        fixture.AddChild(child);
        ParticleSystem parent = MakeParent();
        parent.start_lifetime = MakeConstant(0.11f);
        fixture.AddParent(parent, Type::Death);
        fixture.Parent().Emit(1);
        fixture.RunFrames(12);
        REQUIRE(fixture.child->IsValid());
        CHECK(fixture.ChildCount() == 0);
        CHECK(SDEngine::Tests::IsActive(*fixture.child));
        CHECK_FALSE(fixture.Child().IsPlaying());
        fixture.Parent().Emit(1);
        fixture.RunFrames(6);
        CHECK(fixture.ChildCount() == 4);
    }
}

TEST_CASE("ParticleSubEmitter: the direction")
{
    struct DirectionCase
    {
        Vector3 velocity;
        Quaternion rotation;
        Vector3 axes[3];
    };
    const DirectionCase cases[] = {
        {{1.0f, 0.0f, 0.0f}, {}, {{0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 0.0f}}},
        {{0.0f, 1.0f, 0.0f}, {}, {{-1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 1.0f, 0.0f}}},
        {{0.0f, 0.0f, 1.0f}, {}, {{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}}},
        {{1.0f, 2.0f, 3.0f},
         {},
         {{0.9249f, 0.0913f, -0.3691f}, {-0.2705f, 0.8402f, -0.4700f}, {0.2673f, 0.5345f, 0.8018f}}},
        {{1.0f, 2.0f, 3.0f},
         AxisAngle({1.0f, 0.0f, 0.0f}, -90.0f),
         {{0.9611f, -0.2084f, -0.1814f}, {-0.2673f, -0.5345f, -0.8018f}, {0.0701f, 0.8191f, -0.5694f}}}};
    for (const DirectionCase& item : cases)
    {
        const Matrix4x4 rotation =
            SDEngine::MakeRotation({item.rotation.x, item.rotation.y, item.rotation.z, item.rotation.w});
        const Matrix4x4 result = SDEngine::Scene::ComputeSubEmitterRotation(item.velocity, rotation, rotation);
        for (uint32_t axis = 0; axis < 3; ++axis)
        {
            CheckClose({result.m[axis][0], result.m[axis][1], result.m[axis][2]}, item.axes[axis], 0.0001f);
        }
        CHECK(SDEngine::Scene::ComputeSubEmitterRotation({}, rotation, rotation) == rotation);
        CHECK(SDEngine::Scene::ComputeSubEmitterRotation({std::numeric_limits<float>::infinity(), 0.0f, 0.0f}, rotation,
                                                         rotation) == rotation);
    }
}

TEST_CASE("ParticleSubEmitter: inherited values")
{
    // 何も引き継がない、色、大きさ、回転、寿命。
    for (int inherited = 0; inherited < 5; ++inherited)
    {
        CAPTURE(inherited);
        SubFixture fixture;
        ParticleSystem child = MakeChild(60.0f);
        child.start_color.max_color = {0.5f, 0.25f, 0.75f, 0.5f};
        child.start_size = MakeConstant(3.0f);
        child.start_rotation = MakeConstant(10.0f);
        child.start_lifetime = MakeConstant(4.0f);
        fixture.AddChild(child);
        ParticleSystem parent = MakeParent();
        parent.size_over_lifetime_enabled = true;
        parent.size_over_lifetime = MakeLine(1.0f);
        fixture.AddParent(parent, Type::Birth);
        ParticleSubEmitter& row = fixture.parent->Get<ParticleSystem>().sub_emitters[0];
        row.inherit_color = inherited == 1;
        row.inherit_size = inherited == 2;
        row.inherit_rotation = inherited == 3;
        row.inherit_lifetime = inherited == 4;
        const Particle particle{.age = 0.5f,
                                .lifetime = 2.0f,
                                .start_size = 2.0f,
                                .rotation = 30.0f,
                                .start_color = {0.5f, 0.5f, 0.1f, 0.5f},
                                .seed = 3};
        fixture.Parent().SetParticles(std::span(&particle, 1));
        fixture.Run();
        const std::vector<Particle> particles = fixture.ChildParticles();
        REQUIRE(particles.size() == 1);
        // 年齢 0.516667 で出た。
        const auto multiply = [](float a, float b) {
            return SDEngine::SrgbToLinear(SDEngine::LinearToSrgb(a) * SDEngine::LinearToSrgb(b));
        };
        const bool has_color = inherited == 1;
        CHECK(IsClose(particles[0].start_color.r, has_color ? multiply(0.5f, 0.5f) : 0.5f));
        CHECK(IsClose(particles[0].start_color.g, has_color ? multiply(0.25f, 0.5f) : 0.25f));
        CHECK(IsClose(particles[0].start_color.b, has_color ? multiply(0.75f, 0.1f) : 0.75f));
        CHECK(IsClose(particles[0].start_color.a, has_color ? 0.25f : 0.5f));
        CHECK(IsClose(particles[0].start_size, inherited == 2 ? 1.55f : 3.0f));
        CHECK(IsClose(particles[0].rotation, inherited == 3 ? 40.0f : 10.0f));
        CHECK(IsClose(particles[0].lifetime, inherited == 4 ? 5.9333f : 4.0f));
    }
}

TEST_CASE("ParticleSubEmitter: the probability")
{
    const std::vector<std::set<int>> hits = RunHits(0.5f, 1.0f);
    REQUIRE(hits.size() == 3);
    CHECK(hits[0].size() >= 437);
    CHECK(hits[0].size() <= 563);
    CHECK(hits[1] == hits[0]);
    CHECK(hits[2] == hits[0]);
}

TEST_CASE("ParticleSubEmitter: the burst is drawn at every hit")
{
    const std::vector<std::set<int>> hits = RunHits(1.0f, 0.5f);
    REQUIRE(hits.size() == 3);
    for (const std::set<int>& hit : hits)
    {
        CHECK(hit.size() >= 437);
        CHECK(hit.size() <= 563);
    }
    const auto both = std::ranges::count_if(hits[0], [&hits](int x) { return hits[1].contains(x); });
    CHECK(both >= 196);
    CHECK(both <= 304);
}

TEST_CASE("ParticleSubEmitter: the range of the probability")
{
    using SDEngine::Scene::LimitParticleValue;
    constexpr SDEngine::Scene::ParticleLimit LIMIT = SDEngine::Scene::PARTICLE_SUB_EMITTER_PROBABILITY;
    CHECK(LIMIT.default_value == ParticleSubEmitter{}.emit_probability);
    CHECK(LimitParticleValue(-1.0f, LIMIT) == 0.0f);
    CHECK(LimitParticleValue(2.0f, LIMIT) == 1.0f);
    CHECK(LimitParticleValue(std::numeric_limits<float>::quiet_NaN(), LIMIT) == 1.0f);
}

TEST_CASE("ParticleSubEmitter: the order does not matter")
{
    const auto run = [](bool adds_child_first) {
        SubFixture fixture;
        ParticleSystem child = MakeChild(50.0f);
        child.start_speed = MakeConstant(2.0f);
        fixture.AddChild(child);
        const Entity first_child = *fixture.child;
        fixture.AddParent(MakeParent(), Type::Birth);
        if (!adds_child_first)
        {
            // 親より後に作った子に替える。
            fixture.scene.DestroyEntity(first_child);
            fixture.AddChild(child);
            fixture.parent->Get<ParticleSystem>().sub_emitters[0].system = {fixture.child->GetGuid()};
        }
        fixture.Parent().Emit(1);
        std::vector<std::vector<Particle>> frames;
        for (int frame = 0; frame < 50; ++frame)
        {
            fixture.Run();
            frames.push_back(fixture.ChildParticles());
        }
        return frames;
    };
    const std::vector<std::vector<Particle>> first = run(true);
    CHECK(std::ranges::equal(first, run(false), IsSame));
    CHECK(IsWithinOne(first.back().size(), 50));
}

TEST_CASE("ParticleSubEmitter: a chain")
{
    SubFixture fixture;
    const Entity last = fixture.AddChild(MakeChild(0.0f, {MakeBurst(0.0f, 2.0f)}));
    ParticleSystem middle = MakeChild(0.0f, {MakeBurst(0.0f, 3.0f)});
    middle.start_lifetime = MakeConstant(0.11f);
    fixture.child = fixture.AddParent(middle, Type::Death);
    ParticleSystem parent = MakeParent();
    parent.start_lifetime = MakeConstant(0.11f);
    fixture.AddParent(parent, Type::Death);
    fixture.Parent().Emit(1);
    fixture.RunFrames(6);
    CHECK(fixture.ChildCount() == 3);
    CHECK(fixture.Count(last) == 0);
    fixture.RunFrames(6);
    CHECK(fixture.ChildCount() == 0);
    CHECK(fixture.Count(last) == 6);
}

TEST_CASE("ParticleSubEmitter: itself")
{
    SubFixture fixture;
    const Entity entity = fixture.AddChild(MakeChild(50.0f));
    ParticleSystem& system = fixture.child->Get<ParticleSystem>();
    system.sub_emitters_enabled = true;
    system.sub_emitters = {{.system = {entity.GetGuid()}}};
    const WarningLog log;
    fixture.Run();
    CHECK(log.messages.size() == 1);
    fixture.RunFrames(29);
    CHECK(log.messages.size() == 1);
    CHECK(fixture.ChildCount() == 0);
}

TEST_CASE("ParticleSubEmitter: a cycle")
{
    SubFixture fixture;
    const Entity a = fixture.AddChild(MakeChild(50.0f));
    SetName(a, "SystemA");
    fixture.child = fixture.AddParent(MakeParent(), Type::Birth);
    SetName(*fixture.child, "SystemC");
    fixture.child = fixture.AddParent(MakeParent(), Type::Birth);
    SetName(*fixture.child, "SystemB");
    ParticleSystem& system = fixture.scene.FindEntity(a.GetGuid())->Get<ParticleSystem>();
    system.sub_emitters_enabled = true;
    system.sub_emitters = {{.system = {fixture.child->GetGuid()}}};
    fixture.child = a;
    SetName(fixture.AddParent(MakeParent(), Type::Birth), "SystemD");
    const WarningLog log;
    fixture.Parent().Emit(1);
    fixture.RunFrames(25);
    CHECK(log.messages.size() == 3);
    for (const char* name : {"SystemA", "SystemB", "SystemC"})
    {
        CHECK(log.Count(name) == 1);
    }
    CHECK(IsWithinOne(fixture.ChildCount(), 25));
}

TEST_CASE("ParticleSubEmitter: broken references")
{
    SubFixture fixture;
    ParticleSystem broken = MakeChild(50.0f);
    broken.enabled = false;
    fixture.AddChild(broken);
    const Entity parent = fixture.AddParent(MakeParent(), Type::Birth);
    const Entity removed = fixture.AddChild(MakeChild(50.0f));
    const SDEngine::Guid plain = fixture.AddPlane({}, {});
    ParticleSystem& system = fixture.parent->Get<ParticleSystem>();
    for (const SDEngine::Guid& guid : {removed.GetGuid(), plain, SDEngine::Guid{}, SDEngine::Tests::TestGuid(999)})
    {
        system.sub_emitters.push_back({.system = {guid}});
    }
    const WarningLog log;
    fixture.Parent().Emit(1);
    fixture.RunFrames(3);
    CHECK(fixture.Count(removed) > 0);
    fixture.scene.DestroyEntity(removed);
    fixture.RunFrames(5);
    CHECK(fixture.Count(parent) == 1);

    const Entity target = fixture.AddChild(MakeChild(50.0f, {MakeBurst(0.0f, 5.0f)}));
    fixture.parent->Get<ParticleSystem>().sub_emitters = {{.system = {target.GetGuid()}},
                                                          {.system = {target.GetGuid()}, .type = Type::Death}};
    Particle particle{.lifetime = 0.05f};
    particle.position.x = std::numeric_limits<float>::quiet_NaN();
    std::vector<Particle> particles = {particle, {.lifetime = 0.05f}};
    particles[1].velocity.y = std::numeric_limits<float>::infinity();
    fixture.Parent().SetParticles(particles);
    fixture.RunFrames(5);
    CHECK(fixture.Count(parent) == 0);
    CHECK(fixture.Count(target) == 0);
    CHECK(log.messages.empty());
}

TEST_CASE("ParticleSubEmitter: the preview")
{
    SubFixture fixture;
    const Entity outside = fixture.AddChild(MakeChild(50.0f));
    const Entity inside = fixture.AddChild(MakeChild(50.0f));
    ParticleSystem parent = MakeParent();
    parent.bursts = {MakeBurst(0.0f, 1.0f)};
    parent.sub_emitters.push_back({.system = {outside.GetGuid()}});
    fixture.AddParent(parent, Type::Birth);
    REQUIRE(fixture.scene.SetParent(inside, *fixture.parent, 0).has_value());
    SDEngine::Scene::ParticlePreview preview;
    const SDEngine::Guid selection[] = {fixture.parent->GetGuid()};
    for (int i = 0; i < 10; ++i)
    {
        preview.Update(fixture.scene, selection, true, PARTICLE_FRAME_SECONDS);
    }
    CHECK(IsWithinOne(fixture.Count(inside), 10));
    CHECK(fixture.Count(outside) == 0);
}

TEST_CASE("ParticleSubEmitter: the preview continues after death")
{
    SubFixture fixture;
    ParticleSystem child = MakeChild(0.0f, {MakeBurst(0.0f, 4.0f)});
    child.start_lifetime = MakeConstant(0.5f);
    fixture.AddChild(child);
    ParticleSystem parent = MakeParent();
    parent.looping = false;
    parent.duration = 0.05f;
    parent.bursts = {MakeBurst(0.0f, 1.0f)};
    parent.start_lifetime = MakeConstant(0.11f);
    fixture.AddParent(parent, Type::Death);
    REQUIRE(fixture.scene.SetParent(*fixture.child, *fixture.parent, 0).has_value());
    SDEngine::Scene::ParticlePreview preview;
    const SDEngine::Guid selection[] = {fixture.parent->GetGuid()};
    const auto run = [&](int frames) {
        for (int i = 0; i < frames; ++i)
        {
            preview.Update(fixture.scene, selection, true, PARTICLE_FRAME_SECONDS);
        }
    };
    run(6);
    CHECK(fixture.Count(*fixture.parent) == 0);
    REQUIRE(fixture.ChildCount() == 4);
    CHECK(preview.GetPlayState() == ParticlePlayState::Playing);
    const float age = fixture.ChildParticles()[0].age;
    const float time = preview.GetTime();
    run(1);
    CHECK(IsClose(fixture.ChildParticles()[0].age, age + PARTICLE_FRAME_SECONDS));
    CHECK(IsClose(preview.GetTime(), time + PARTICLE_FRAME_SECONDS));
    run(30);
    CHECK(fixture.ChildCount() == 0);
    CHECK(preview.GetPlayState() == ParticlePlayState::Stopped);
}

TEST_CASE("ParticleSubEmitter: a steady state does not allocate")
{
    SubFixture fixture;
    ParticleSystem child = MakeChild(10.0f, {MakeBurst(0.0f, 1.0f)});
    child.start_lifetime = MakeConstant(0.2f);
    child.max_particles = 10000;
    fixture.AddChild(child);
    ParticleSystem parent = MakeParent();
    parent.rate_over_time = MakeConstant(1000.0f);
    parent.max_particles = 2000;
    parent.sub_emitters.push_back({.system = {fixture.child->GetGuid()}, .type = Type::Death});
    fixture.AddParent(parent, Type::Birth);
    fixture.RunFrames(60);
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    fixture.RunFrames(100);
    const uint64_t after = SDEngine::Tests::GetThreadAllocationCount();
    INFO("allocations in 100 frames: " << (after - before));
    CHECK(fixture.Count(*fixture.parent) >= 990);
    CHECK(fixture.ChildCount() > 1000);
#ifdef NDEBUG
    CHECK(after - before == 0);
#endif
}
