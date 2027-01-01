#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <span>
#include <vector>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "Common/TestGuid.h"
#include "Core/Math.h"
#include "RenderPipeline/RenderScene.h"
#include "Runtime/ParticleExtract.h"
#include "Scene/ParticleSceneTestHelpers.h"
#include "Scene/ParticleTestHelpers.h"
#include "Scene/Particles/ParticleControl.h"
#include "Scene/Particles/ParticleSystemRenderer.h"

// スクリプトから、粒の一覧を読み、書き換える。
namespace
{
    using SDEngine::AssetRef;
    using SDEngine::Color;
    using SDEngine::Guid;
    using SDEngine::Quaternion;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::GetParticleColor;
    using SDEngine::Scene::GetParticleFrame;
    using SDEngine::Scene::GetParticleProgress;
    using SDEngine::Scene::GetParticleSize;
    using SDEngine::Scene::Particle;
    using SDEngine::Scene::ParticleControl;
    using SDEngine::Scene::ParticleSimulationSpace;
    using SDEngine::Scene::ParticleStopAction;
    using SDEngine::Scene::ParticleStopMode;
    using SDEngine::Scene::ParticleSystem;
    using SDEngine::Scene::ParticleSystemRenderer;
    using SDEngine::Scene::ParticleTargets;
    using SDEngine::Scene::Transform;
    using SDEngine::Tests::InvalidParticleCase;
    using SDEngine::Tests::IsActive;
    using SDEngine::Tests::IsSameParticle;
    using SDEngine::Tests::MakeConstant;
    using SDEngine::Tests::MakeInvalidParticleCases;
    using SDEngine::Tests::MakeSystem;
    using SDEngine::Tests::MakeValidParticle;
    using SDEngine::Tests::PARTICLE_FRAME_SECONDS;
    using SDEngine::Tests::ParticleCategoryWarningCounter;
    using SDEngine::Tests::ParticleFixture;
    using SDEngine::Tests::TestGuid;

    constexpr float TOLERANCE = 0.001f;
    constexpr float FRAME_TOLERANCE = 0.0001f;
    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
    constexpr float POSITIVE_INFINITY = std::numeric_limits<float>::infinity();
    // 空だと、描く一覧に入らない。
    const AssetRef MATERIAL = {.guid = *Guid::Parse("7b0200000000000000000000000002a5"), .file_id = 2100000};
    // Y に 90 度。
    constexpr Quaternion TURNED = {0.0f, 0.70710678f, 0.0f, 0.70710678f};

    [[nodiscard]] bool IsNear(float value, float expected, float tolerance = TOLERANCE)
    {
        return std::abs(value - expected) <= tolerance;
    }

    [[nodiscard]] ParticleSystem MakeQuietSystem()
    {
        ParticleSystem system = MakeSystem();
        system.rate_over_time = MakeConstant(0.0f);
        return system;
    }

    [[nodiscard]] std::vector<Particle> MakeThree()
    {
        return {MakeValidParticle(), MakeValidParticle(), MakeValidParticle()};
    }

    // 部品 1 つを動かす。
    struct ListFixture : ParticleFixture
    {
        explicit ListFixture(const ParticleSystem& system, const Transform& transform = {})
            : entity(this->Add(1, system, transform)), control(this->scene, this->entity)
        {
        }

        [[nodiscard]] std::vector<Particle> Now()
        {
            return this->Particles(this->entity);
        }

        Entity entity;
        ParticleControl control;
    };

    // 書いた 3 つの粒が、書いた直後と 1 秒後に、動かずに残っている。
    void CheckStaysStill(ListFixture& fixture)
    {
        for (int round = 0; round < 2; ++round)
        {
            CAPTURE(round);
            const std::vector<Particle> particles = fixture.Now();
            REQUIRE(particles.size() == 3);
            for (const Particle& particle : particles)
            {
                CHECK(IsNear(particle.position.x, 1.0f, FRAME_TOLERANCE));
                CHECK(IsNear(particle.age, 1.0f, FRAME_TOLERANCE));
            }
            CHECK(fixture.control.IsAlive());
            CHECK_FALSE(fixture.control.IsPlaying());
            CHECK(IsActive(fixture.entity));
            if (round == 0)
            {
                fixture.RunFrames(50);
            }
        }
    }

    struct WrittenCounts
    {
        size_t written = 0;
        size_t emitted = 0;
    };

    // 書いた粒は位置の x が 1 以上、出た粒は 0。
    [[nodiscard]] WrittenCounts CountWritten(const std::vector<Particle>& particles)
    {
        WrittenCounts counts;
        for (const Particle& particle : particles)
        {
            ++(particle.position.x > 0.5f ? counts.written : counts.emitted);
        }
        return counts;
    }
}

TEST_CASE("ParticleList: read values")
{
    for (const bool is_local : {true, false})
    {
        CAPTURE(is_local);
        ParticleSystem system = MakeSystem();
        system.simulation_space = is_local ? ParticleSimulationSpace::Local : ParticleSimulationSpace::World;
        system.start_speed = MakeConstant(5.0f);
        system.gravity_modifier = MakeConstant(1.0f);
        system.start_size = MakeConstant(2.0f);
        system.start_rotation = MakeConstant(30.0f);
        system.start_color.max_color = {0.5f, 0.25f, 0.75f, 0.8f};
        system.size_over_lifetime_enabled = true;
        system.rotation_over_lifetime_enabled = true;
        system.color_over_lifetime_enabled = true;
        system.color_over_lifetime.max_gradient.alpha_keys = {{.time = 0.0f, .alpha = 1.0f},
                                                              {.time = 1.0f, .alpha = 0.0f}};
        ListFixture fixture(
            system, {.local_position = {1.0f, 2.0f, 3.0f}, .local_rotation = TURNED, .local_scale = {2.0f, 3.0f, 4.0f}});
        fixture.entity.Add(ParticleSystemRenderer{.material = MATERIAL});
        fixture.RunFrames(50);

        std::vector<Particle> read(100);
        const uint32_t count = fixture.control.GetParticles(read);
        const std::vector<Particle> row = fixture.Now();
        REQUIRE(count >= 1);
        REQUIRE(count == row.size());
        for (uint32_t i = 0; i < count; ++i)
        {
            CAPTURE(i);
            CHECK(IsSameParticle(read[i], row[i], 0.0f));
        }
        if (is_local)
        {
            // 部品から見た値で、拡大を掛ける前。世界では、Y に 90 度回って x へ進んでいる。
            CHECK(IsNear(read[0].position.x, 0.0f));
            CHECK(IsNear(read[0].velocity.z, 5.0f));
        }

        SDEngine::RenderPipeline::RenderScene out;
        SDEngine::ExtractParticles(fixture.scene, out);
        REQUIRE(out.particles.size() == count);
        for (uint32_t i = 0; i < count; ++i)
        {
            CAPTURE(i);
            const float size = GetParticleSize(system, read[i]);
            const Color color = GetParticleColor(system, read[i]);
            CHECK(IsNear(out.particles[i].width, size * 2.0f));
            CHECK(IsNear(out.particles[i].height, size * 3.0f));
            CHECK(IsNear(out.particles[i].color.r, color.r));
            CHECK(IsNear(out.particles[i].color.g, color.g));
            CHECK(IsNear(out.particles[i].color.b, color.b));
            CHECK(IsNear(out.particles[i].color.a, color.a));
        }
    }
}

TEST_CASE("ParticleList: written particles move")
{
    ListFixture fixture(MakeSystem());
    fixture.RunFrames(50);
    std::vector<Particle> particles = fixture.Now();
    REQUIRE_FALSE(particles.empty());
    for (Particle& particle : particles)
    {
        particle.position = {10.0f, 0.0f, 0.0f};
        particle.velocity = {1.0f, 0.0f, 0.0f};
    }
    fixture.control.SetParticles(particles);

    std::vector<Particle> read(particles.size());
    REQUIRE(fixture.control.GetParticles(read) == particles.size());
    for (size_t i = 0; i < particles.size(); ++i)
    {
        CAPTURE(i);
        CHECK(IsSameParticle(read[i], particles[i], 0.0f));
    }

    fixture.Run();
    const std::vector<Particle> moved = fixture.Now();
    REQUIRE(moved.size() >= particles.size());
    for (size_t i = 0; i < particles.size(); ++i)
    {
        CAPTURE(i);
        CHECK(IsNear(moved[i].position.x, 10.02f, FRAME_TOLERANCE));
        CHECK(IsNear(moved[i].age, particles[i].age + PARTICLE_FRAME_SECONDS, FRAME_TOLERANCE));
    }

    fixture.RunFrames(49);
    const size_t added = fixture.Count(fixture.entity) - particles.size();
    CHECK(added >= 9);
    CHECK(added <= 10);
}

TEST_CASE("ParticleList: small and large arrays")
{
    SUBCASE("読む")
    {
        ListFixture fixture(MakeSystem());
        fixture.RunFrames(27);
        REQUIRE(fixture.Count(fixture.entity) == 5);
        std::array<Particle, 10> buffer;
        for (const size_t length : {size_t{0}, size_t{3}, size_t{10}})
        {
            CAPTURE(length);
            for (Particle& particle : buffer)
            {
                particle.position.x = 99.0f;
            }
            const uint32_t count = fixture.control.GetParticles(std::span(buffer).first(length));
            REQUIRE(count == std::min<size_t>(length, 5));
            for (size_t i = 0; i < buffer.size(); ++i)
            {
                CAPTURE(i);
                if (i < count)
                {
                    CHECK(IsNear(buffer[i].age, 0.44f - 0.1f * static_cast<float>(i)));
                }
                else
                {
                    CHECK(buffer[i].position.x == 99.0f);
                }
            }
        }
    }
    SUBCASE("書く")
    {
        ParticleSystem system = MakeSystem();
        system.max_particles = 10;
        ListFixture fixture(system);
        std::vector<Particle> particles;
        for (int i = 0; i < 20; ++i)
        {
            Particle particle = MakeValidParticle();
            // i 番目は、1.11 + 0.1 × i 秒後に消える。
            particle.age = 3.89f - 0.1f * static_cast<float>(i);
            particles.push_back(particle);
        }
        fixture.control.SetParticles(particles);
        WrittenCounts counts = CountWritten(fixture.Now());
        CHECK(counts.written == 20);
        CHECK(counts.emitted == 0);

        fixture.RunFrames(50);
        counts = CountWritten(fixture.Now());
        CHECK(counts.written == 20);
        CHECK(counts.emitted == 0);

        // 105 フレーム。10 に減っても、上限に届いているので出ない。
        fixture.RunFrames(55);
        counts = CountWritten(fixture.Now());
        CHECK(counts.written == 10);
        CHECK(counts.emitted == 0);

        // 129 フレーム。106 フレーム目から、上限を下回って出る。
        fixture.RunFrames(24);
        counts = CountWritten(fixture.Now());
        CHECK(counts.written == 5);
        CHECK(counts.emitted >= 4);
        CHECK(counts.emitted <= 5);
    }
}

TEST_CASE("ParticleList: an empty list clears")
{
    ListFixture fixture(MakeSystem());
    fixture.RunFrames(50);
    REQUIRE(fixture.Count(fixture.entity) > 0);
    fixture.control.SetParticles({});
    CHECK(fixture.Count(fixture.entity) == 0);
    CHECK(fixture.control.IsPlaying());
    CHECK(fixture.control.IsEmitting());
    fixture.RunFrames(50);
    CHECK(fixture.Count(fixture.entity) >= 9);
    CHECK(fixture.Count(fixture.entity) <= 10);
}

TEST_CASE("ParticleList: dead particles")
{
    ListFixture fixture(MakeQuietSystem());
    const ParticleCategoryWarningCounter warnings;
    std::vector<Particle> particles(6, MakeValidParticle());
    particles[0].lifetime = 0.0f;
    particles[1].lifetime = -1.0f;
    particles[2].age = 5.0f;
    particles[3].age = -1.0f;
    particles[4].age = -POSITIVE_INFINITY;
    fixture.control.SetParticles(particles);

    const std::vector<Particle> written = fixture.Now();
    REQUIRE(written.size() == 4);
    CHECK(written[0].age == 0.0f);
    CHECK(written[0].lifetime == 0.0f);
    CHECK(written[1].age == 0.0f);
    CHECK(written[2].age == 0.0f);
    CHECK(written[3].age == 1.0f);

    fixture.Run();
    const std::vector<Particle> moved = fixture.Now();
    REQUIRE(moved.size() == 3);
    CHECK(IsNear(moved[0].age, 0.02f, FRAME_TOLERANCE));
    CHECK(IsNear(moved[1].age, 0.02f, FRAME_TOLERANCE));
    CHECK(IsNear(moved[2].age, 1.02f, FRAME_TOLERANCE));
    CHECK(warnings.count == 0);
}

TEST_CASE("ParticleList: invalid particles stay")
{
    for (const InvalidParticleCase& item : MakeInvalidParticleCases())
    {
        CAPTURE(item.name);
        ListFixture fixture(MakeQuietSystem());
        const ParticleCategoryWarningCounter warnings;
        Particle last = MakeValidParticle();
        last.position.x = 2.0f;
        const std::array<Particle, 3> particles = {MakeValidParticle(), item.particle, last};
        fixture.control.SetParticles(particles);

        const std::vector<Particle> written = fixture.Now();
        REQUIRE(written.size() == item.count);
        Particle expected = item.particle;
        expected.age = item.written_age;
        if (item.count == 3)
        {
            CHECK(IsSameParticle(written[1], expected, 0.0f));
        }

        fixture.Run();
        const std::vector<Particle> moved = fixture.Now();
        REQUIRE(moved.size() == item.count);
        CHECK(IsNear(moved.front().position.x, 1.02f, FRAME_TOLERANCE));
        CHECK(IsNear(moved.back().position.x, 2.02f, FRAME_TOLERANCE));
        if (item.count == 3)
        {
            // 有限でない値は、足しても掛けても有限に戻らない。
            expected.position.x += expected.velocity.x * PARTICLE_FRAME_SECONDS;
            expected.position.y += expected.velocity.y * PARTICLE_FRAME_SECONDS;
            expected.position.z += expected.velocity.z * PARTICLE_FRAME_SECONDS;
            expected.age += PARTICLE_FRAME_SECONDS;
            CHECK(IsSameParticle(moved[1], expected, FRAME_TOLERANCE));
        }

        fixture.RunFrames(299);
        CHECK(fixture.Count(fixture.entity) == item.count_after_300_frames);
        CHECK(warnings.count == 0);
    }
}

TEST_CASE("ParticleList: progress without a finite lifetime")
{
    ParticleSystem system = MakeQuietSystem();
    system.size_over_lifetime_enabled = true;
    system.color_over_lifetime_enabled = true;
    system.color_over_lifetime.max_gradient.alpha_keys = {{.time = 0.0f, .alpha = 1.0f}, {.time = 1.0f, .alpha = 0.0f}};
    system.rotation_over_lifetime_enabled = true;
    system.rotation_over_lifetime = MakeConstant(45.0f);
    system.texture_sheet_animation_enabled = true;
    system.texture_sheet_tiles_x = 4;
    system.texture_sheet_tiles_y = 2;
    ListFixture fixture(system);
    std::vector<Particle> particles(4, MakeValidParticle());
    particles[0].lifetime = 0.0f;
    particles[1].lifetime = NOT_A_NUMBER;
    particles[2].lifetime = POSITIVE_INFINITY;
    particles[3].age = NOT_A_NUMBER;
    fixture.control.SetParticles(particles);

    const std::vector<Particle> written = fixture.Now();
    REQUIRE(written.size() == 4);
    for (size_t i = 0; i < written.size(); ++i)
    {
        CAPTURE(i);
        CHECK(GetParticleSize(system, written[i]) == 0.0f);
        CHECK(GetParticleColor(system, written[i]).a == 1.0f);
        CHECK(GetParticleFrame(system, written[i]) == 0);
    }

    fixture.Run();
    const std::vector<Particle> moved = fixture.Now();
    REQUIRE(moved.size() == 3);
    for (const Particle& particle : moved)
    {
        CHECK(IsNear(particle.rotation, 0.9f, FRAME_TOLERANCE));
    }

    CHECK(GetParticleProgress(1.0f, 4.0f) == 0.25f);
    CHECK(GetParticleProgress(0.0f, 0.0f) == 0.0f);
    CHECK(GetParticleProgress(1.0f, 0.0f) == 0.0f);
    CHECK(GetParticleProgress(NOT_A_NUMBER, 5.0f) == 0.0f);
    CHECK(GetParticleProgress(1.0f, NOT_A_NUMBER) == 0.0f);
    CHECK(GetParticleProgress(1.0f, POSITIVE_INFINITY) == 0.0f);
}

TEST_CASE("ParticleList: states")
{
    ParticleSystem system = MakeSystem();
    system.stop_action = ParticleStopAction::Disable;
    const std::vector<Particle> three = MakeThree();

    SUBCASE("一時停止")
    {
        ListFixture fixture(system);
        fixture.RunFrames(50);
        fixture.control.Pause();
        fixture.control.SetParticles(three);
        CheckStaysStill(fixture);
        fixture.control.Play();
        fixture.Run();
        const std::vector<Particle> particles = fixture.Now();
        REQUIRE_FALSE(particles.empty());
        CHECK(IsNear(particles[0].position.x, 1.02f, FRAME_TOLERANCE));
    }
    SUBCASE("停止（Stop Action が済んだあと）")
    {
        system.stop_action = ParticleStopAction::None;
        ListFixture fixture(system);
        fixture.RunFrames(50);
        fixture.control.Stop(ParticleTargets::WithChildren, ParticleStopMode::StopEmittingAndClear);
        fixture.Run();
        // 先に Disable にすると、上の 1 フレームでエンティティが無効になり、書けない。
        fixture.entity.Get<ParticleSystem>().stop_action = ParticleStopAction::Disable;
        fixture.control.SetParticles(three);
        CheckStaysStill(fixture);
        // Stop Action は、1 回の再生で 1 度だけ。
        fixture.control.Clear();
        fixture.Run();
        CHECK(IsActive(fixture.entity));
    }
    SUBCASE("停止（同じフレーム）")
    {
        ListFixture fixture(system);
        fixture.RunFrames(50);
        fixture.control.Stop(ParticleTargets::WithChildren, ParticleStopMode::StopEmittingAndClear);
        fixture.control.SetParticles(three);
        CheckStaysStill(fixture);
        // 粒があるあいだ待っていた Stop Action を、粒が 0 になった次の更新で行う。
        fixture.control.SetParticles({});
        fixture.Run();
        CHECK_FALSE(IsActive(fixture.entity));
    }
    SUBCASE("始めていない")
    {
        system.play_on_awake = false;
        ListFixture fixture(system);
        fixture.control.SetParticles(three);
        CheckStaysStill(fixture);
    }
    SUBCASE("始めていない部品に空を書く")
    {
        system.play_on_awake = false;
        ListFixture fixture(system);
        fixture.control.SetParticles({});
        CHECK(fixture.Count(fixture.entity) == 0);
        fixture.Run();
        CHECK(IsActive(fixture.entity));
        CHECK_FALSE(fixture.control.IsAlive());
        CHECK_FALSE(fixture.control.IsPlaying());
    }
    SUBCASE("始める前に Pause")
    {
        // Prewarm がオフだと、時刻がまだ 0 なので、続きから出しても初めから出しても同じ結果になる。
        system.play_on_awake = false;
        system.prewarm = true;
        system.duration = 1.0f;
        system.start_lifetime = MakeConstant(1.0f);
        ListFixture fixture(system);
        fixture.control.Pause();
        fixture.control.SetParticles(three);
        CheckStaysStill(fixture);
        fixture.control.Play();
        CHECK(fixture.control.IsPlaying());
        const std::vector<Particle> particles = fixture.Now();
        CHECK(particles.size() >= 8);
        CHECK(particles.size() <= 10);
        CHECK(std::ranges::all_of(particles, [](const Particle& particle) { return particle.position.x == 0.0f; }));
    }
}

TEST_CASE("ParticleList: invalid targets")
{
    ParticleFixture fixture;
    const Entity destroyed = fixture.Add(1, MakeSystem());
    fixture.scene.DestroyEntity(destroyed);
    const Entity plain = *fixture.scene.CreateEntity(TestGuid(2));
    ParticleSystem system = MakeSystem();
    system.enabled = false;
    const Entity disabled = fixture.Add(3, system);
    const ParticleCategoryWarningCounter warnings;
    const std::vector<Particle> three = MakeThree();
    for (int i = 0; i < 10; ++i)
    {
        for (const Entity entity : {destroyed, plain, disabled})
        {
            ParticleControl control(fixture.scene, entity);
            std::array<Particle, 4> buffer;
            for (Particle& particle : buffer)
            {
                particle.position.x = 99.0f;
            }
            CHECK(control.GetParticles(buffer) == 0);
            CHECK(std::ranges::all_of(buffer, [](const Particle& particle) { return particle.position.x == 99.0f; }));
            control.SetParticles(three);
            CHECK(control.GetParticleCount() == 0);
        }
    }
    CHECK(warnings.count == 3);
}

TEST_CASE("ParticleList: calls do not allocate")
{
    constexpr size_t COUNT = 1000;
    ListFixture fixture(MakeSystem());
    Particle particle = MakeValidParticle();
    particle.lifetime = 1000.0f;
    std::vector<Particle> buffer(COUNT, particle);
    fixture.control.SetParticles(buffer);
    size_t total = 0;
    const auto run_frames = [&](int count) {
        for (int frame = 0; frame < count; ++frame)
        {
            const uint32_t read = fixture.control.GetParticles(buffer);
            total += read;
            fixture.control.SetParticles(std::span(buffer).first(read));
            fixture.Run();
        }
    };
    run_frames(60);
    total = 0;
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    run_frames(100);
    const uint64_t after = SDEngine::Tests::GetThreadAllocationCount();
    INFO("allocations in 100 frames: " << (after - before));
    CHECK(total == 100 * COUNT);
#ifdef NDEBUG
    CHECK(after - before == 0);
#endif
}
