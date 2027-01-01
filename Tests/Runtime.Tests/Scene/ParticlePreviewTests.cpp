#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <memory>
#include <vector>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "Common/TestGuid.h"
#include "Core/Guid.h"
#include "Scene/EntityInfo.h"
#include "Scene/ParticleSceneTestHelpers.h"
#include "Scene/ParticleTestHelpers.h"
#include "Scene/Particles/ParticleCollisionEvents.h"
#include "Scene/Particles/ParticlePreview.h"
#include "Scene/Particles/ParticleScene.h"
#include "Scene/Particles/ParticleSystem.h"
#include "Scene/Scene.h"
#include "Scene/SceneDigest.h"
#include "Scene/Transform.h"

// 停止中に、選んだ Particle System を動かす。ランタイムと同じ順（試し再生、次に SystemRunner）で回す。
namespace
{
    using SDEngine::Guid;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::Particle;
    using SDEngine::Scene::ParticlePlayState;
    using SDEngine::Scene::ParticlePreview;
    using SDEngine::Scene::ParticleSystem;
    using SDEngine::Scene::Transform;
    using SDEngine::Tests::FRAMES_PER_SECOND;
    using SDEngine::Tests::MakeConstant;
    using SDEngine::Tests::MakeSystem;
    using SDEngine::Tests::PARTICLE_FRAME_SECONDS;
    using SDEngine::Tests::ParticleFixture;
    using SDEngine::Tests::SetActive;
    using SDEngine::Tests::TestGuid;

    constexpr SDEngine::Scene::FrameAdvance EDITING{};
    constexpr float TOLERANCE = 0.001f;

    struct PreviewFixture : ParticleFixture
    {
        void Select(std::initializer_list<Entity> entities)
        {
            this->selection.clear();
            for (const Entity& entity : entities)
            {
                this->selection.push_back(entity.GetGuid());
            }
        }

        void Step(int frames = 1)
        {
            for (int i = 0; i < frames; ++i)
            {
                this->preview.Update(this->scene, this->selection, true, PARTICLE_FRAME_SECONDS);
                this->Run(PARTICLE_FRAME_SECONDS, EDITING);
            }
        }

        // 再生中の 1 フレーム。
        void Play(int frames = 1)
        {
            for (int i = 0; i < frames; ++i)
            {
                this->preview.Update(this->scene, this->selection, false, PARTICLE_FRAME_SECONDS);
                this->Run();
            }
        }

        [[nodiscard]] float OldestAge(Entity entity)
        {
            float oldest = 0.0f;
            for (const Particle& particle : this->Particles(entity))
            {
                oldest = std::max(oldest, particle.age);
            }
            return oldest;
        }

        ParticlePreview preview;
        std::vector<Guid> selection;
    };

    [[nodiscard]] bool IsNear(float value, float expected)
    {
        return std::abs(value - expected) <= TOLERANCE;
    }

    [[nodiscard]] bool IsBetween(size_t value, size_t low, size_t high)
    {
        return value >= low && value <= high;
    }

    // 位置と年齢が、ビットまで同じか。
    [[nodiscard]] bool IsSame(const std::vector<Particle>& left, const std::vector<Particle>& right)
    {
        if (left.size() != right.size())
        {
            return false;
        }
        for (size_t i = 0; i < left.size(); ++i)
        {
            if (std::memcmp(&left[i].position, &right[i].position, sizeof(left[i].position)) != 0 ||
                std::memcmp(&left[i].age, &right[i].age, sizeof(left[i].age)) != 0)
            {
                return false;
            }
        }
        return true;
    }

    // Looping がオフで、1 秒だけ出し、1.5 秒で粒が無くなる。
    [[nodiscard]] ParticleSystem MakeShortSystem()
    {
        ParticleSystem system = MakeSystem();
        system.looping = false;
        system.duration = 1.0f;
        system.start_lifetime = MakeConstant(0.5f);
        return system;
    }

    // 根 R、子 M、孫 G（部品なし）、ひ孫 C、R の兄弟 S。
    struct GroupFixture : PreviewFixture
    {
        GroupFixture()
            : root(this->Add(1, MakeSystem())), middle(this->Add(2, MakeSystem())),
              gap(*this->scene.CreateEntity(TestGuid(3))), child(this->Add(4, MakeSystem())),
              sibling(this->Add(5, MakeSystem()))
        {
            this->gap.Add(Transform{});
            REQUIRE(this->scene.SetParent(this->middle, this->root, 0).has_value());
            REQUIRE(this->scene.SetParent(this->gap, this->middle, 0).has_value());
            REQUIRE(this->scene.SetParent(this->child, this->gap, 0).has_value());
        }

        [[nodiscard]] std::array<bool, 4> Rows()
        {
            return {this->Row(this->root) != nullptr, this->Row(this->middle) != nullptr,
                    this->Row(this->child) != nullptr, this->Row(this->sibling) != nullptr};
        }

        Entity root;
        Entity middle;
        Entity gap;
        Entity child;
        Entity sibling;
    };
}

TEST_CASE("ParticlePreview: selecting plays and deselecting clears")
{
    PreviewFixture fixture;
    const Entity entity = fixture.Add(1, MakeSystem());
    fixture.Step();
    CHECK_FALSE(fixture.preview.IsActive());
    CHECK(fixture.Row(entity) == nullptr);

    fixture.Select({entity});
    fixture.Step(FRAMES_PER_SECOND);
    CHECK(fixture.preview.IsActive());
    CHECK(fixture.preview.GetPlayState() == ParticlePlayState::Playing);
    CHECK(IsBetween(fixture.Count(entity), 9, 10));
    CHECK(IsNear(fixture.preview.GetTime(), 1.0f));

    fixture.Select({});
    fixture.Step();
    CHECK(fixture.Row(entity) == nullptr);
    CHECK_FALSE(fixture.preview.IsActive());
}

TEST_CASE("ParticlePreview: pause, restart and stop")
{
    PreviewFixture fixture;
    const Entity entity = fixture.Add(1, MakeSystem());
    fixture.Select({entity});
    fixture.Step(FRAMES_PER_SECOND);
    CHECK(IsNear(fixture.preview.GetTime(), 1.0f));

    fixture.preview.Pause();
    const std::vector<Particle> before = fixture.Particles(entity);
    fixture.Step(FRAMES_PER_SECOND);
    CHECK(fixture.preview.GetPlayState() == ParticlePlayState::Paused);
    CHECK(IsNear(fixture.preview.GetTime(), 1.0f));
    CHECK(IsSame(fixture.Particles(entity), before));

    fixture.preview.Play();
    fixture.Step(FRAMES_PER_SECOND);
    CHECK(IsNear(fixture.preview.GetTime(), 2.0f));
    CHECK(fixture.OldestAge(entity) > 1.8f);

    fixture.preview.Restart();
    fixture.Step(FRAMES_PER_SECOND / 2);
    CHECK(IsNear(fixture.preview.GetTime(), 0.5f));
    CHECK(fixture.OldestAge(entity) <= 0.5f + TOLERANCE);

    fixture.preview.Stop();
    fixture.Step(FRAMES_PER_SECOND);
    CHECK(fixture.preview.GetPlayState() == ParticlePlayState::Stopped);
    CHECK(fixture.preview.GetTime() == 0.0f);
    CHECK(fixture.Count(entity) == 0);
    CHECK(fixture.preview.IsActive());

    fixture.preview.Play();
    fixture.Step(FRAMES_PER_SECOND / 2);
    CHECK(IsNear(fixture.preview.GetTime(), 0.5f));
    CHECK(IsBetween(fixture.Count(entity), 4, 5));

    fixture.preview.Pause();
    fixture.preview.Restart();
    fixture.Step();
    CHECK(fixture.preview.GetPlayState() == ParticlePlayState::Playing);
    CHECK(IsNear(fixture.preview.GetTime(), PARTICLE_FRAME_SECONDS));

    fixture.preview.Stop();
    fixture.preview.Restart();
    fixture.Step();
    CHECK(fixture.preview.GetPlayState() == ParticlePlayState::Playing);
    CHECK(IsNear(fixture.preview.GetTime(), PARTICLE_FRAME_SECONDS));
}

TEST_CASE("ParticlePreview: speed")
{
    // TaskScheduler は同時に 1 つしか作れないので、比べる相手を先に回して閉じる。
    float normal_age = 0.0f;
    {
        PreviewFixture normal;
        const Entity normal_entity = normal.Add(1, MakeSystem());
        normal.Select({normal_entity});
        normal.Step(FRAMES_PER_SECOND * 2);
        normal_age = normal.OldestAge(normal_entity);
    }

    PreviewFixture fast;
    const Entity fast_entity = fast.Add(1, MakeSystem());
    fast.Select({fast_entity});
    fast.preview.SetSpeed(2.0f);
    fast.Step(FRAMES_PER_SECOND);

    CHECK(IsNear(fast.preview.GetTime(), 2.0f));
    CHECK(fast.OldestAge(fast_entity) > 1.8f);
    CHECK(IsNear(fast.OldestAge(fast_entity), normal_age));

    for (const float stopped : {0.0f, -1.0f})
    {
        fast.preview.SetSpeed(stopped);
        CHECK(fast.preview.GetSpeed() == 0.0f);
        const float oldest = fast.OldestAge(fast_entity);
        fast.Step(10);
        CHECK(IsNear(fast.preview.GetTime(), 2.0f));
        CHECK(fast.OldestAge(fast_entity) == oldest);
    }

    fast.preview.SetSpeed(3.0f);
    fast.preview.SetSpeed(std::numeric_limits<float>::quiet_NaN());
    CHECK(fast.preview.GetSpeed() == 3.0f);
    fast.preview.SetSpeed(std::numeric_limits<float>::infinity());
    CHECK(fast.preview.GetSpeed() == 3.0f);
    fast.preview.SetSpeed(1000.0f);
    CHECK(fast.preview.GetSpeed() == ParticlePreview::MAX_SPEED);
    CHECK(ParticlePreview::MAX_SPEED == 100.0f);

    // 速さは、組を選び直しても残る。
    fast.Select({});
    fast.Step();
    fast.Select({fast_entity});
    fast.Step();
    CHECK(fast.preview.GetSpeed() == 100.0f);
}

TEST_CASE("ParticlePreview: the group")
{
    SUBCASE("the root and a middle part select the whole group")
    {
        for (const bool selects_root : {true, false})
        {
            GroupFixture fixture;
            fixture.Select({selects_root ? fixture.root : fixture.middle});
            fixture.Step(FRAMES_PER_SECOND);
            CHECK(fixture.Rows() == std::array{true, true, true, false});
            CHECK(IsBetween(fixture.Count(fixture.root), 9, 10));
            CHECK(IsBetween(fixture.Count(fixture.middle), 9, 10));
            CHECK(IsBetween(fixture.Count(fixture.child), 9, 10));
        }
    }
    SUBCASE("an entity without the component selects nothing")
    {
        GroupFixture fixture;
        fixture.Select({fixture.gap});
        fixture.Step(FRAMES_PER_SECOND);
        CHECK(fixture.Rows() == std::array{false, false, false, false});
        CHECK_FALSE(fixture.preview.IsActive());
    }
    SUBCASE("the walk up stops at a parent without the component")
    {
        GroupFixture fixture;
        fixture.Select({fixture.child});
        fixture.Step(FRAMES_PER_SECOND);
        CHECK(fixture.Rows() == std::array{false, false, true, false});
    }
    SUBCASE("a part selected twice advances once")
    {
        GroupFixture fixture;
        fixture.Select({fixture.root, fixture.child});
        fixture.Step(FRAMES_PER_SECOND);
        CHECK(fixture.Rows() == std::array{true, true, true, false});
        CHECK(IsBetween(fixture.Count(fixture.child), 9, 10));
        CHECK(fixture.OldestAge(fixture.child) <= 1.0f + TOLERANCE);
        CHECK(IsNear(fixture.preview.GetTime(), 1.0f));
    }
    SUBCASE("two groups")
    {
        GroupFixture fixture;
        fixture.Select({fixture.root, fixture.sibling});
        fixture.Step(FRAMES_PER_SECOND);
        CHECK(fixture.Rows() == std::array{true, true, true, true});
        CHECK(IsBetween(fixture.Count(fixture.sibling), 9, 10));
    }
}

TEST_CASE("ParticlePreview: selecting inside the group continues")
{
    GroupFixture fixture;
    fixture.Select({fixture.root});
    fixture.Step(FRAMES_PER_SECOND);
    fixture.Select({fixture.middle});
    fixture.Step(FRAMES_PER_SECOND);
    CHECK(IsNear(fixture.preview.GetTime(), 2.0f));
    CHECK(fixture.OldestAge(fixture.child) > 1.8f);

    fixture.Select({fixture.sibling});
    fixture.Step();
    CHECK(IsNear(fixture.preview.GetTime(), PARTICLE_FRAME_SECONDS));
    CHECK(fixture.Rows() == std::array{false, false, false, true});
}

TEST_CASE("ParticlePreview: settings that do not apply")
{
    for (const auto action :
         {SDEngine::Scene::ParticleStopAction::Disable, SDEngine::Scene::ParticleStopAction::Destroy})
    {
        CAPTURE(static_cast<int>(action));
        PreviewFixture fixture;
        ParticleSystem system = MakeShortSystem();
        system.play_on_awake = false;
        system.stop_action = action;
        const Entity entity = fixture.Add(1, system);
        fixture.Select({entity});
        fixture.Step(FRAMES_PER_SECOND / 2);
        CHECK(fixture.Count(entity) > 0);
        CHECK(fixture.preview.GetPlayState() == ParticlePlayState::Playing);

        fixture.Step(FRAMES_PER_SECOND * 2);
        CHECK(fixture.preview.GetPlayState() == ParticlePlayState::Stopped);
        const float end = fixture.preview.GetTime();
        CHECK(end >= 1.0f);

        // 終わったあとは、自動で始まらない。Stop Action も行わない。
        fixture.Step(FRAMES_PER_SECOND);
        CHECK(fixture.preview.GetPlayState() == ParticlePlayState::Stopped);
        CHECK(fixture.preview.GetTime() == end);
        CHECK(fixture.Count(entity) == 0);
        REQUIRE(fixture.scene.FindEntity(TestGuid(1)).has_value());
        CHECK(SDEngine::Tests::IsActive(entity));
    }
}

TEST_CASE("ParticlePreview: playing removes the preview")
{
    for (const bool plays_on_awake : {true, false})
    {
        CAPTURE(plays_on_awake);
        ParticleSystem system = MakeSystem();
        system.start_speed = MakeConstant(1.0f);
        system.play_on_awake = plays_on_awake;

        std::vector<Particle> expected;
        {
            ParticleFixture reference;
            const Entity reference_entity = reference.Add(1, system);
            reference.RunFrames(FRAMES_PER_SECOND / 2);
            expected = reference.Particles(reference_entity);
        }
        CHECK(expected.empty() == !plays_on_awake);

        PreviewFixture fixture;
        const Entity entity = fixture.Add(1, system);
        fixture.Select({entity});
        fixture.Step(FRAMES_PER_SECOND);
        REQUIRE(IsBetween(fixture.Count(entity), 9, 10));

        fixture.Play();
        if (plays_on_awake)
        {
            CHECK(fixture.Count(entity) <= 1);
            CHECK(fixture.OldestAge(entity) <= PARTICLE_FRAME_SECONDS);
        }
        else
        {
            CHECK(fixture.Count(entity) == 0);
        }
        CHECK_FALSE(fixture.preview.IsActive());
        fixture.Play(FRAMES_PER_SECOND / 2 - 1);
        CHECK(IsSame(fixture.Particles(entity), expected));
    }
}

TEST_CASE("ParticlePreview: playing entities are not touched")
{
    ParticleSystem system = MakeSystem();
    system.start_speed = MakeConstant(1.0f);

    std::vector<Particle> expected;
    {
        ParticleFixture reference;
        const Entity reference_entity = reference.Add(1, system);
        reference.RunFrames(FRAMES_PER_SECOND);
        expected = reference.Particles(reference_entity);
    }
    REQUIRE(IsBetween(expected.size(), 9, 10));

    PreviewFixture fixture;
    const Entity entity = fixture.Add(1, system);
    fixture.Select({entity});
    fixture.Play(FRAMES_PER_SECOND);
    CHECK_FALSE(fixture.preview.IsActive());
    CHECK(IsSame(fixture.Particles(entity), expected));
}

TEST_CASE("ParticlePreview: the scene does not change")
{
    PreviewFixture fixture;
    const Entity entity = fixture.Add(1, MakeSystem());
    fixture.Step();
    const auto before = SDEngine::Scene::ComputeSceneDigest(fixture.scene);

    fixture.Select({entity});
    fixture.Step(10);
    fixture.preview.Pause();
    fixture.Step(2);
    fixture.preview.Play();
    fixture.Step(2);
    fixture.preview.Restart();
    fixture.Step(2);
    fixture.preview.Stop();
    fixture.Step(2);
    fixture.preview.SetSpeed(2.0f);
    fixture.preview.Play();
    fixture.Step(5);
    REQUIRE(fixture.Count(entity) > 0);
    CHECK(SDEngine::Scene::ComputeSceneDigest(fixture.scene) == before);

    fixture.Select({});
    fixture.Step();
    CHECK(SDEngine::Scene::ComputeSceneDigest(fixture.scene) == before);
}

TEST_CASE("ParticlePreview: the target disappears")
{
    PreviewFixture fixture;
    const Entity entity = fixture.Add(1, MakeSystem());
    fixture.Select({entity});
    fixture.Step(FRAMES_PER_SECOND);
    REQUIRE(IsBetween(fixture.Count(entity), 9, 10));

    SUBCASE("the component is removed")
    {
        entity.Remove<ParticleSystem>();
        fixture.Step();
        CHECK(fixture.Row(entity) == nullptr);
        CHECK_FALSE(fixture.preview.IsActive());
    }
    SUBCASE("the entity is destroyed")
    {
        fixture.scene.Destroy(TestGuid(1));
        fixture.scene.FlushEntityCommands({});
        REQUIRE_FALSE(fixture.scene.FindEntity(TestGuid(1)).has_value());
        fixture.Step();
        REQUIRE(fixture.scene.GetParticleScene() != nullptr);
        CHECK(fixture.scene.GetParticleScene()->GetInstances().empty());
        CHECK_FALSE(fixture.preview.IsActive());
    }
    SUBCASE("the entity is disabled and enabled again")
    {
        SetActive(entity, false);
        fixture.Step(FRAMES_PER_SECOND);
        CHECK(fixture.Count(entity) == 0);
        CHECK(fixture.preview.IsActive());
        CHECK(fixture.preview.GetPlayState() == ParticlePlayState::Playing);
        CHECK(IsNear(fixture.preview.GetTime(), 2.0f));

        SetActive(entity, true);
        fixture.Step(FRAMES_PER_SECOND / 2);
        CHECK(IsBetween(fixture.Count(entity), 4, 5));
        CHECK(fixture.OldestAge(entity) <= 0.5f + TOLERANCE);
    }
}

TEST_CASE("ParticlePreview: the scene is replaced")
{
    ParticlePreview preview;
    const std::vector<Guid> selection{TestGuid(1)};
    const auto make = [] {
        auto scene = std::make_unique<SDEngine::Scene::Scene>();
        Entity entity = *scene->CreateEntity(TestGuid(1));
        entity.Add(Transform{});
        entity.Add(MakeSystem());
        return scene;
    };

    auto first = make();
    const uint32_t first_id = first->FindEntity(TestGuid(1))->GetPickId();
    for (int i = 0; i < FRAMES_PER_SECOND; ++i)
    {
        preview.Update(*first, selection, true, PARTICLE_FRAME_SECONDS);
    }
    REQUIRE(IsNear(preview.GetTime(), 1.0f));
    first.reset();

    auto second = make();
    REQUIRE(second->FindEntity(TestGuid(1))->GetPickId() == first_id);
    preview.Update(*second, selection, true, PARTICLE_FRAME_SECONDS);
    CHECK(preview.GetPlayState() == ParticlePlayState::Playing);
    CHECK(IsNear(preview.GetTime(), PARTICLE_FRAME_SECONDS));
}

TEST_CASE("ParticlePreview: a disabled child does not keep the group playing")
{
    PreviewFixture fixture;
    const Entity root = fixture.Add(1, MakeShortSystem());
    const Entity child = fixture.Add(2, MakeSystem());
    REQUIRE(fixture.scene.SetParent(child, root, 0).has_value());
    SetActive(child, false);
    fixture.Select({root});
    fixture.Step(FRAMES_PER_SECOND * 3);
    CHECK(fixture.preview.GetPlayState() == ParticlePlayState::Stopped);
    const float end = fixture.preview.GetTime();
    CHECK(end >= 1.0f);
    CHECK(end < 2.0f);

    fixture.Step(FRAMES_PER_SECOND);
    CHECK(fixture.preview.GetTime() == end);
}

TEST_CASE("ParticlePreview: moving while paused leaves no trail")
{
    PreviewFixture fixture;
    ParticleSystem system = MakeSystem();
    system.simulation_space = SDEngine::Scene::ParticleSimulationSpace::World;
    system.rate_over_distance = MakeConstant(2.0f);
    const Entity entity = fixture.Add(1, system);
    fixture.Select({entity});
    fixture.Step(FRAMES_PER_SECOND);

    fixture.preview.Pause();
    fixture.Step();
    const size_t paused_count = fixture.Count(entity);
    REQUIRE(IsBetween(paused_count, 9, 10));
    for (int i = 0; i < 10; ++i)
    {
        entity.Get<Transform>().local_position.x += 1.0f;
        fixture.Step();
        CHECK(fixture.Count(entity) == paused_count);
    }

    fixture.preview.Play();
    fixture.Step();
    CHECK(fixture.Count(entity) <= paused_count + 1);
    fixture.Step(FRAMES_PER_SECOND - 1);

    const std::vector<Particle> particles = fixture.Particles(entity);
    REQUIRE(particles.size() > paused_count);
    size_t old_count = 0;
    for (const Particle& particle : particles)
    {
        const bool is_old = IsNear(particle.position.x, 0.0f);
        old_count += is_old ? 1u : 0u;
        CHECK((is_old || IsNear(particle.position.x, 10.0f)));
    }
    CHECK(old_count == paused_count);
}

TEST_CASE("ParticlePreview: no allocation in steady state")
{
    // 寿命を短くして、初めの 60 フレームのうちに、粒の数が増えなくなるようにする。
    ParticleSystem system = MakeSystem();
    system.start_lifetime = MakeConstant(0.5f);
    PreviewFixture fixture;
    const Entity root = fixture.Add(1, system);
    for (uint32_t id = 2; id <= 4; ++id)
    {
        REQUIRE(fixture.scene.SetParent(fixture.Add(id, system), root, 0).has_value());
    }
    fixture.Select({root});
    const auto update = [&fixture](int frames) {
        for (int i = 0; i < frames; ++i)
        {
            fixture.preview.Update(fixture.scene, fixture.selection, true, PARTICLE_FRAME_SECONDS);
        }
    };
    update(60);
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    update(100);
    const uint64_t after = SDEngine::Tests::GetThreadAllocationCount();
    CHECK(after - before == 0);
    CHECK(fixture.Count(root) > 0);
}

TEST_CASE("ParticlePreview: collisions leave no events")
{
    for (const bool prewarm : {false, true})
    {
        CAPTURE(prewarm);
        PreviewFixture fixture;
        const Entity plane = *fixture.scene.CreateEntity(TestGuid(2));
        plane.Add(Transform{});
        ParticleSystem system = MakeSystem();
        system.start_size = MakeConstant(0.2f);
        system.gravity_modifier = MakeConstant(1.0f);
        system.rate_over_time = MakeConstant(50.0f);
        system.prewarm = prewarm;
        system.collision_enabled = true;
        system.collision_planes = {{plane.GetGuid()}};
        system.collision_send_messages = true;
        const Entity entity = fixture.Add(1, system, {.local_position = {0.0f, 1.0f, 0.0f}});
        fixture.Select({entity});
        bool has_bounced = false;
        for (uint32_t frame = 0; frame < 100; ++frame)
        {
            CAPTURE(frame);
            fixture.Step();
            CHECK(SDEngine::Scene::GetParticleCollisionEvents(fixture.scene).empty());
            for (const Particle& particle : fixture.Particles(entity))
            {
                // Local の粒なので、部品の高さを足す。
                CHECK((prewarm || particle.position.y + 1.0f >= 0.0999f));
                has_bounced = has_bounced || particle.velocity.y > 0.0f;
            }
        }
        CHECK(has_bounced);
    }
}
