#include <algorithm>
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
#include "Scene/ParticleSceneTestHelpers.h"
#include "Scene/ParticleTestHelpers.h"
#include "Scene/Particles/ParticleControl.h"

// スクリプトから、Particle System を動かす。
namespace
{
    using SDEngine::Vector3;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::Particle;
    using SDEngine::Scene::ParticleControl;
    using SDEngine::Scene::ParticlePlayState;
    using SDEngine::Scene::ParticleSimulationSpace;
    using SDEngine::Scene::ParticleStopAction;
    using SDEngine::Scene::ParticleStopMode;
    using SDEngine::Scene::ParticleSystem;
    using SDEngine::Scene::ParticleTargets;
    using SDEngine::Scene::Transform;
    using SDEngine::Tests::FRAMES_PER_SECOND;
    using SDEngine::Tests::IsActive;
    using SDEngine::Tests::MakeBurst;
    using SDEngine::Tests::MakeConstant;
    using SDEngine::Tests::ParticleFixture;
    using SDEngine::Tests::SetActive;
    using SDEngine::Tests::TestGuid;

    constexpr ParticleTargets SELF = ParticleTargets::SelfOnly;
    constexpr ParticleTargets ALL = ParticleTargets::WithChildren;
    constexpr ParticleStopMode CLEAR = ParticleStopMode::StopEmittingAndClear;
    constexpr float TOLERANCE = 0.001f;

    [[nodiscard]] ParticleSystem MakeSystem()
    {
        ParticleSystem system = SDEngine::Tests::MakeSystem();
        system.duration = 5.0f;
        return system;
    }

    [[nodiscard]] ParticleSystem MakeBurstSystem()
    {
        ParticleSystem system = MakeSystem();
        system.bursts = {MakeBurst(0.5f, 5.0f)};
        return system;
    }

    [[nodiscard]] ParticleSystem MakeWaitingSystem()
    {
        ParticleSystem system = MakeSystem();
        system.play_on_awake = false;
        return system;
    }

    // 1 秒出して、粒が 2 秒で消える。
    [[nodiscard]] ParticleSystem MakeShortSystem()
    {
        ParticleSystem system = MakeSystem();
        system.looping = false;
        system.duration = 1.0f;
        system.start_lifetime = MakeConstant(2.0f);
        return system;
    }

    [[nodiscard]] ParticleSystem MakePrewarmSystem()
    {
        ParticleSystem system = MakeSystem();
        system.prewarm = true;
        system.duration = 1.0f;
        system.start_lifetime = MakeConstant(1.0f);
        return system;
    }

    [[nodiscard]] bool IsNear(float value, float expected, float tolerance = TOLERANCE)
    {
        return std::abs(value - expected) <= tolerance;
    }

    // before の粒が、after の初めに同じ順で残り、年齢が added だけ増えている。
    void CheckAges(const std::vector<Particle>& before, const std::vector<Particle>& after, float added)
    {
        REQUIRE(after.size() >= before.size());
        for (size_t i = 0; i < before.size(); ++i)
        {
            CAPTURE(i);
            CHECK(IsNear(after[i].age, before[i].age + added));
        }
    }

    // 部品 1 つを動かす。
    struct ControlFixture : ParticleFixture
    {
        explicit ControlFixture(const ParticleSystem& system, const Transform& transform = {})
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

    // 親（部品）、部品の無い子、その下の部品。
    struct FamilyFixture : ParticleFixture
    {
        explicit FamilyFixture(const ParticleSystem& system)
            : parent(this->Add(1, system)), middle(*this->scene.CreateEntity(TestGuid(2))),
              grandchild(this->Add(3, system))
        {
            REQUIRE(this->scene.SetParent(this->middle, this->parent, 0).has_value());
            REQUIRE(this->scene.SetParent(this->grandchild, this->middle, 0).has_value());
        }

        [[nodiscard]] ParticleControl Parent()
        {
            return {this->scene, this->parent};
        }

        [[nodiscard]] ParticleControl Grandchild()
        {
            return {this->scene, this->grandchild};
        }

        Entity parent;
        Entity middle;
        Entity grandchild;
    };

    class ParticleWarningCounter
    {
      public:
        ParticleWarningCounter()
        {
            this->handle = SDEngine::AddLogSink([this](const SDEngine::LogEntry& entry) {
                if (entry.category == "Particles" && entry.level == SDEngine::LogLevel::Warning)
                {
                    ++this->count;
                }
            });
        }

        ~ParticleWarningCounter()
        {
            SDEngine::RemoveLogSink(this->handle);
        }

        ParticleWarningCounter(const ParticleWarningCounter&) = delete;
        ParticleWarningCounter& operator=(const ParticleWarningCounter&) = delete;

        int count = 0;

      private:
        SDEngine::LogSinkHandle handle{};
    };

    void CheckState(const ParticleControl& control, bool is_playing, bool is_emitting, bool is_alive, uint32_t count)
    {
        CHECK(control.IsPlaying() == is_playing);
        CHECK(control.IsEmitting() == is_emitting);
        CHECK(control.IsAlive() == is_alive);
        CHECK(control.GetParticleCount() == count);
    }

    // 9 つの関数を全部呼ぶ。読む関数は、使えない相手の値を返す。
    void CallAllOnUnusable(ParticleControl control)
    {
        control.Play();
        control.Pause();
        control.Stop();
        control.Clear();
        control.Emit(1);
        CheckState(control, false, false, false, 0);
    }
}

TEST_CASE("ParticleControl: stop keeps or clears")
{
    ControlFixture fixture(MakeSystem());
    fixture.RunFrames(FRAMES_PER_SECOND);
    SUBCASE("出すのをやめる")
    {
        fixture.control.Stop();
        CHECK(fixture.control.GetParticleCount() == 9);
        fixture.Run();
        CHECK(fixture.control.GetParticleCount() == 9);
        fixture.RunFrames(5 * FRAMES_PER_SECOND);
        CHECK(fixture.control.GetParticleCount() == 0);
    }
    SUBCASE("すぐ全部消す")
    {
        CHECK(fixture.control.GetParticleCount() == 9);
        fixture.control.Stop(ALL, CLEAR);
        CHECK(fixture.control.GetParticleCount() == 0);
        fixture.RunFrames(FRAMES_PER_SECOND);
        CHECK(fixture.control.GetParticleCount() == 0);
    }
}

TEST_CASE("ParticleControl: clear")
{
    ControlFixture fixture(MakeBurstSystem());
    fixture.RunFrames(FRAMES_PER_SECOND);
    CHECK(fixture.control.GetParticleCount() == 14);
    fixture.control.Clear();
    CheckState(fixture.control, true, true, true, 0);
    fixture.RunFrames(FRAMES_PER_SECOND);
    CHECK(fixture.control.GetParticleCount() == 10);
}

TEST_CASE("ParticleControl: pause and play")
{
    ControlFixture fixture(MakeSystem());
    fixture.RunFrames(FRAMES_PER_SECOND);
    const std::vector<Particle> before = fixture.Now();
    REQUIRE(before.size() == 9);
    fixture.control.Pause();
    fixture.RunFrames(FRAMES_PER_SECOND);
    CHECK(fixture.Now().size() == 9);
    CheckAges(before, fixture.Now(), 0.0f);
    fixture.control.Play();
    fixture.Run();
    CHECK(fixture.Now().size() == 10);
    CheckAges(before, fixture.Now(), 0.02f);
}

TEST_CASE("ParticleControl: play after stop restarts the time")
{
    SUBCASE("Burst をもう一度出す")
    {
        ControlFixture fixture(MakeBurstSystem());
        fixture.RunFrames(FRAMES_PER_SECOND);
        CHECK(fixture.control.GetParticleCount() == 14);
        fixture.control.Stop();
        fixture.control.Play();
        CHECK(fixture.control.GetParticleCount() == 14);
        fixture.RunFrames(FRAMES_PER_SECOND);
        CHECK(fixture.control.GetParticleCount() == 28);
    }
    SUBCASE("Start Delay をもう一度待つ")
    {
        ParticleSystem system = MakeSystem();
        system.start_delay = MakeConstant(0.5f);
        ControlFixture fixture(system);
        const auto is_four_or_five = [](uint32_t count) { return count == 4 || count == 5; };
        fixture.RunFrames(FRAMES_PER_SECOND);
        const uint32_t first = fixture.control.GetParticleCount();
        CHECK(is_four_or_five(first));
        fixture.control.Stop();
        fixture.control.Play();
        CHECK(fixture.control.GetParticleCount() == first);
        fixture.RunFrames(23);
        CHECK(fixture.control.GetParticleCount() == first);
        fixture.RunFrames(27);
        CHECK(is_four_or_five(fixture.control.GetParticleCount() - first));
    }
}

TEST_CASE("ParticleControl: moving while paused leaves no trail")
{
    ParticleSystem system = MakeSystem();
    system.simulation_space = ParticleSimulationSpace::World;
    system.rate_over_distance = MakeConstant(2.0f);
    ControlFixture fixture(system);
    fixture.RunFrames(FRAMES_PER_SECOND);
    fixture.control.Pause();
    for (int frame = 0; frame < 10; ++frame)
    {
        fixture.entity.Get<Transform>().local_position.x += 1.0f;
        fixture.Run();
        CHECK(fixture.control.GetParticleCount() == 9);
    }
    fixture.control.Play();
    fixture.Run();
    CHECK(fixture.control.GetParticleCount() == 10);
    fixture.RunFrames(FRAMES_PER_SECOND - 1);
    const std::vector<Particle> particles = fixture.Now();
    REQUIRE(particles.size() == 19);
    for (size_t i = 0; i < particles.size(); ++i)
    {
        CAPTURE(i);
        CHECK(IsNear(particles[i].position.x, i < 9 ? 0.0f : 10.0f));
    }
}

TEST_CASE("ParticleControl: moving after stop leaves no trail")
{
    ParticleSystem system = MakeSystem();
    system.simulation_space = ParticleSimulationSpace::World;
    system.rate_over_distance = MakeConstant(2.0f);
    // 粒を残す Stop は、粒が残るあいだ再生中のままなので、すぐ全部消す Stop と分けて確かめる。
    for (const bool is_clear : {false, true})
    {
        CAPTURE(is_clear);
        ControlFixture fixture(system);
        fixture.RunFrames(FRAMES_PER_SECOND);
        REQUIRE(fixture.control.GetParticleCount() == 9);
        const size_t kept = is_clear ? 0 : 9;
        fixture.control.Stop(ALL, is_clear ? CLEAR : ParticleStopMode::StopEmitting);
        fixture.entity.Get<Transform>().local_position.x += 10.0f;
        fixture.control.Play();
        fixture.Run();
        CHECK(fixture.control.GetParticleCount() == kept);
        fixture.RunFrames(FRAMES_PER_SECOND - 1);
        const std::vector<Particle> particles = fixture.Now();
        REQUIRE(particles.size() == kept + 9);
        for (size_t i = 0; i < particles.size(); ++i)
        {
            CAPTURE(i);
            CHECK(IsNear(particles[i].position.x, i < kept ? 0.0f : 10.0f));
        }
    }
}

TEST_CASE("ParticleControl: the scale changes while paused")
{
    ControlFixture fixture(MakeSystem());
    fixture.RunFrames(FRAMES_PER_SECOND);
    const std::vector<Particle> before = fixture.Now();
    REQUIRE(before.size() == 9);
    fixture.control.Pause();
    fixture.entity.Get<Transform>().local_scale = {2.0f, 2.0f, 2.0f};
    fixture.Run();
    const auto* const row = fixture.Row(fixture.entity);
    REQUIRE(row != nullptr);
    CHECK(row->play_state == ParticlePlayState::Paused);
    for (const Vector3& scale : {row->size_scale, row->position_scale})
    {
        CHECK(scale.x == 2.0f);
        CHECK(scale.y == 2.0f);
        CHECK(scale.z == 2.0f);
    }
    CHECK(fixture.Now().size() == 9);
    CheckAges(before, fixture.Now(), 0.0f);
}

TEST_CASE("ParticleControl: a second playback also stops")
{
    for (const bool is_emit : {false, true})
    {
        for (const ParticleStopAction action : {ParticleStopAction::None, ParticleStopAction::Disable})
        {
            CAPTURE(is_emit);
            CAPTURE(static_cast<int>(action));
            ControlFixture fixture(MakeShortSystem());
            fixture.RunFrames(175);
            CheckState(fixture.control, false, false, false, 0);
            // 初めから Disable にすると、無効から戻すことになり、止まった部品からの再生を通らない。
            fixture.entity.Get<ParticleSystem>().stop_action = action;
            if (is_emit)
            {
                fixture.control.Emit(3);
                CheckState(fixture.control, true, false, true, 3);
                fixture.RunFrames(105);
            }
            else
            {
                fixture.control.Play();
                CheckState(fixture.control, true, true, true, 0);
                fixture.RunFrames(175);
            }
            CHECK(IsActive(fixture.entity) == (action == ParticleStopAction::None));
            CheckState(fixture.control, false, false, false, 0);
        }
    }
}

TEST_CASE("ParticleControl: play while playing")
{
    ControlFixture fixture(MakeBurstSystem());
    fixture.RunFrames(FRAMES_PER_SECOND);
    CHECK(fixture.control.GetParticleCount() == 14);
    fixture.control.Play();
    CheckState(fixture.control, true, true, true, 14);
    fixture.RunFrames(FRAMES_PER_SECOND);
    CHECK(fixture.control.GetParticleCount() == 28);
}

TEST_CASE("ParticleControl: pause and stop together")
{
    SUBCASE("一時停止してから、出すのをやめる")
    {
        ControlFixture fixture(MakeBurstSystem());
        fixture.RunFrames(FRAMES_PER_SECOND);
        const std::vector<Particle> before = fixture.Now();
        fixture.control.Pause();
        fixture.control.Stop();
        CheckState(fixture.control, false, false, true, 14);
        fixture.RunFrames(FRAMES_PER_SECOND);
        CheckState(fixture.control, false, false, true, 14);
        CheckAges(before, fixture.Now(), 0.0f);
        fixture.control.Play();
        fixture.RunFrames(FRAMES_PER_SECOND);
        CHECK(fixture.control.GetParticleCount() == 28);
    }
    SUBCASE("出すのをやめてから、一時停止する")
    {
        ControlFixture fixture(MakeBurstSystem());
        fixture.RunFrames(FRAMES_PER_SECOND);
        fixture.control.Stop();
        fixture.control.Pause();
        fixture.RunFrames(FRAMES_PER_SECOND);
        fixture.control.Play();
        CheckState(fixture.control, true, true, true, 14);
        fixture.RunFrames(FRAMES_PER_SECOND);
        CHECK(fixture.control.GetParticleCount() == 24);
    }
    SUBCASE("すぐ全部消してから、一時停止する")
    {
        ControlFixture fixture(MakeBurstSystem());
        fixture.RunFrames(FRAMES_PER_SECOND);
        fixture.control.Stop(ALL, CLEAR);
        fixture.control.Pause();
        CheckState(fixture.control, false, false, true, 0);
        fixture.control.Play();
        fixture.RunFrames(FRAMES_PER_SECOND);
        CHECK(fixture.control.GetParticleCount() == 14);
    }
    SUBCASE("一時停止してから、すぐ全部消す")
    {
        ControlFixture fixture(MakeBurstSystem());
        fixture.RunFrames(FRAMES_PER_SECOND);
        fixture.control.Pause();
        fixture.control.Stop(ALL, CLEAR);
        CheckState(fixture.control, false, false, false, 0);
        fixture.control.Play();
        fixture.RunFrames(FRAMES_PER_SECOND);
        CHECK(fixture.control.GetParticleCount() == 14);
    }
    SUBCASE("出し終わってから、一時停止する")
    {
        ParticleSystem system = MakeShortSystem();
        system.bursts = {MakeBurst(0.5f, 5.0f)};
        ControlFixture fixture(system);
        fixture.RunFrames(55);
        fixture.control.Pause();
        fixture.control.Play();
        CheckState(fixture.control, true, false, true, 14);
        fixture.RunFrames(20);
        CheckState(fixture.control, true, false, true, 14);
    }
}

TEST_CASE("ParticleControl: play prewarms again")
{
    ControlFixture fixture(MakePrewarmSystem());
    const auto is_warm = [&fixture] {
        const uint32_t count = fixture.control.GetParticleCount();
        return count >= 8 && count <= 10;
    };
    CHECK(is_warm());
    SUBCASE("すぐ全部消したあと")
    {
        fixture.control.Stop(ALL, CLEAR);
        CHECK(fixture.control.GetParticleCount() == 0);
        fixture.control.Play();
        CHECK(is_warm());
    }
    SUBCASE("粒が全部消えたあと")
    {
        fixture.control.Stop();
        fixture.RunFrames(2 * FRAMES_PER_SECOND);
        CHECK(fixture.control.GetParticleCount() == 0);
        fixture.control.Play();
        CHECK(is_warm());
    }
    SUBCASE("粒が残っているあいだ")
    {
        fixture.control.Stop();
        fixture.control.Play();
        CHECK(is_warm());
        const std::vector<Particle> particles = fixture.Now();
        for (size_t i = 1; i < particles.size(); ++i)
        {
            CAPTURE(i);
            CHECK(IsNear(particles[i - 1].age - particles[i].age, 0.1f));
        }
    }
}

TEST_CASE("ParticleControl: before the first update")
{
    ParticleSystem system = MakeSystem();
    uint32_t first = 0;
    uint32_t last = 0;
    const auto call = [&](auto&& function) {
        ControlFixture fixture(system);
        function(fixture);
        CHECK(fixture.control.GetParticleCount() == first);
        fixture.RunFrames(FRAMES_PER_SECOND);
        CHECK(fixture.control.GetParticleCount() == last);
    };
    SUBCASE("Emit")
    {
        first = 5;
        last = 14;
        call([](ControlFixture& fixture) { fixture.control.Emit(5); });
    }
    SUBCASE("Stop")
    {
        call([](ControlFixture& fixture) { fixture.control.Stop(); });
    }
    SUBCASE("Pause")
    {
        call([](ControlFixture& fixture) { fixture.control.Pause(); });
    }
    SUBCASE("Play")
    {
        last = 9;
        call([](ControlFixture& fixture) { fixture.control.Play(); });
    }
    SUBCASE("Play On Awake がオフの Play")
    {
        system.play_on_awake = false;
        last = 9;
        call([](ControlFixture& fixture) { fixture.control.Play(); });
    }
    SUBCASE("有効に戻した直後の Emit")
    {
        first = 5;
        last = 14;
        call([](ControlFixture& fixture) {
            SetActive(fixture.entity, false);
            fixture.Run();
            SetActive(fixture.entity, true);
            fixture.control.Emit(5);
        });
    }
}

TEST_CASE("ParticleControl: children")
{
    for (const ParticleTargets targets : {ALL, SELF})
    {
        const bool reaches = targets == ALL;
        CAPTURE(reaches);
        {
            FamilyFixture fixture(MakeWaitingSystem());
            fixture.Parent().Play(targets);
            CHECK(fixture.Parent().IsPlaying());
            CHECK(fixture.Grandchild().IsPlaying() == reaches);
        }
        {
            FamilyFixture fixture(MakeSystem());
            fixture.RunFrames(FRAMES_PER_SECOND);
            fixture.Parent().Stop(targets);
            CHECK_FALSE(fixture.Parent().IsEmitting());
            CheckState(fixture.Grandchild(), true, !reaches, true, 9);
        }
        {
            FamilyFixture fixture(MakeSystem());
            fixture.RunFrames(FRAMES_PER_SECOND);
            fixture.Parent().Pause(targets);
            CHECK_FALSE(fixture.Parent().IsPlaying());
            CheckState(fixture.Grandchild(), !reaches, !reaches, true, 9);
        }
        {
            FamilyFixture fixture(MakeSystem());
            fixture.RunFrames(FRAMES_PER_SECOND);
            fixture.Parent().Clear(targets);
            CHECK(fixture.Parent().GetParticleCount() == 0);
            CheckState(fixture.Grandchild(), true, true, true, reaches ? 0 : 9);
        }
        {
            FamilyFixture fixture(MakeSystem());
            fixture.RunFrames(FRAMES_PER_SECOND);
            fixture.Parent().Stop(SELF, CLEAR);
            CHECK(fixture.Parent().GetParticleCount() == 0);
            CHECK(fixture.Grandchild().GetParticleCount() == 9);
            CHECK(fixture.Parent().IsAlive(targets) == reaches);
        }
    }
}

TEST_CASE("ParticleControl: a disabled child is skipped without a warning")
{
    const ParticleWarningCounter warnings;
    FamilyFixture fixture(MakeSystem());
    SetActive(fixture.grandchild, false);
    fixture.Parent().Play();
    fixture.Parent().Stop(ALL, CLEAR);
    CHECK_FALSE(fixture.Parent().IsAlive());
    CHECK(warnings.count == 0);
}

TEST_CASE("ParticleControl: emit")
{
    SUBCASE("Emission がオフでも、上限まで出す")
    {
        ParticleSystem system = MakeSystem();
        system.emission_enabled = false;
        system.max_particles = 20;
        ControlFixture fixture(system);
        fixture.control.Emit(30);
        CHECK(fixture.control.GetParticleCount() == 20);
    }
    SUBCASE("始めていない部品では、Prewarm の粒も時間の粒も出さない")
    {
        ParticleSystem system = MakeWaitingSystem();
        system.prewarm = true;
        ControlFixture fixture(system);
        fixture.control.Emit(5);
        CheckState(fixture.control, true, false, true, 5);
        fixture.RunFrames(FRAMES_PER_SECOND);
        CheckState(fixture.control, true, false, true, 5);
    }
    SUBCASE("一時停止を解く")
    {
        ControlFixture fixture(MakeSystem());
        fixture.RunFrames(FRAMES_PER_SECOND);
        const std::vector<Particle> before = fixture.Now();
        fixture.control.Pause();
        fixture.control.Emit(5);
        CheckState(fixture.control, true, false, true, 14);
        fixture.RunFrames(FRAMES_PER_SECOND);
        CHECK(fixture.control.GetParticleCount() == 14);
        CheckAges(before, fixture.Now(), 1.0f);
        fixture.control.Play();
        fixture.RunFrames(FRAMES_PER_SECOND);
        CHECK(fixture.control.GetParticleCount() == 23);
    }
    SUBCASE("0 個なら、状態を変えない")
    {
        ControlFixture fixture(MakeSystem());
        fixture.RunFrames(FRAMES_PER_SECOND);
        fixture.control.Pause();
        fixture.control.Emit(0);
        CheckState(fixture.control, false, false, true, 9);
    }
}

TEST_CASE("ParticleControl: states")
{
    SUBCASE("Play On Awake がオン")
    {
        ControlFixture fixture(MakeSystem());
        CheckState(fixture.control, true, true, true, 0);
        fixture.RunFrames(FRAMES_PER_SECOND);
        CheckState(fixture.control, true, true, true, 9);
        SUBCASE("Pause")
        {
            fixture.control.Pause();
            CheckState(fixture.control, false, false, true, 9);
        }
        SUBCASE("出すのをやめる")
        {
            fixture.control.Stop();
            CheckState(fixture.control, true, false, true, 9);
            fixture.RunFrames(5 * FRAMES_PER_SECOND);
            CheckState(fixture.control, false, false, false, 0);
        }
        SUBCASE("すぐ全部消す")
        {
            fixture.control.Stop(ALL, CLEAR);
            CheckState(fixture.control, false, false, false, 0);
        }
    }
    SUBCASE("作った直後の Pause")
    {
        ControlFixture fixture(MakeSystem());
        fixture.control.Pause();
        CheckState(fixture.control, false, false, true, 0);
    }
    SUBCASE("Play On Awake がオフ")
    {
        ControlFixture fixture(MakeWaitingSystem());
        SUBCASE("何もしない")
        {
            fixture.RunFrames(FRAMES_PER_SECOND);
            CheckState(fixture.control, false, false, false, 0);
        }
        SUBCASE("Pause、Emit")
        {
            fixture.control.Pause();
            CheckState(fixture.control, false, false, true, 0);
            fixture.control.Emit(3);
            CheckState(fixture.control, true, false, true, 3);
        }
        SUBCASE("Emit")
        {
            fixture.control.Emit(3);
            CheckState(fixture.control, true, false, true, 3);
            fixture.RunFrames(255);
            CheckState(fixture.control, false, false, false, 0);
        }
    }
    SUBCASE("Looping がオフ")
    {
        ControlFixture fixture(MakeShortSystem());
        fixture.RunFrames(55);
        CheckState(fixture.control, true, false, true, 9);
        fixture.RunFrames(120);
        CheckState(fixture.control, false, false, false, 0);
    }
}

TEST_CASE("ParticleControl: a new entity uses its transform")
{
    ParticleSystem system = MakeWaitingSystem();
    system.simulation_space = ParticleSimulationSpace::World;
    ControlFixture fixture(system, Transform{.local_position = {0.0f, 2.0f, 0.0f}});
    const Entity parent = *fixture.scene.CreateEntity(TestGuid(2));
    parent.Add(Transform{.local_position = {10.0f, 0.0f, 0.0f}});
    REQUIRE(fixture.scene.SetParent(fixture.entity, parent, 0).has_value());
    fixture.control.Emit(1);
    fixture.entity.Get<Transform>().local_position.y = 3.0f;
    fixture.control.Emit(1);
    const std::vector<Particle> particles = fixture.Now();
    REQUIRE(particles.size() == 2);
    for (size_t i = 0; i < 2; ++i)
    {
        CAPTURE(i);
        CHECK(IsNear(particles[i].position.x, 10.0f));
        CHECK(IsNear(particles[i].position.y, 2.0f + static_cast<float>(i)));
        CHECK(IsNear(particles[i].position.z, 0.0f));
    }
}

TEST_CASE("ParticleControl: prewarm uses the scene gravity")
{
    ParticleSystem system = MakeWaitingSystem();
    system.simulation_space = ParticleSimulationSpace::World;
    system.gravity_modifier = MakeConstant(1.0f);
    system.prewarm = true;
    ControlFixture fixture(system);
    const auto transform = SDEngine::Scene::SystemRegistry::Get().Find("TransformSystem");
    REQUIRE(transform.has_value());
    const std::array<SDEngine::Scene::SystemDesc, 1> table = {transform->get()};
    const auto schedule = SDEngine::Scene::BuildSchedule(table);
    REQUIRE(schedule.has_value());
    SDEngine::Scene::SystemRunner runner(*schedule);
    SDEngine::Asset::PhysicsManagerSettings settings;
    settings.gravity = {0.0f, -1.0f, 0.0f};
    runner.SetPhysicsSettings(settings);
    fixture.scheduler.BeginFrame();
    runner.Run(fixture.scene, SDEngine::Tests::PARTICLE_PLAYING, SDEngine::Tests::PARTICLE_FRAME_SECONDS);

    const Vector3 gravity = fixture.scene.GetGravity();
    CHECK(gravity.x == 0.0f);
    CHECK(gravity.y == -1.0f);
    CHECK(gravity.z == 0.0f);
    fixture.control.Play();
    const std::vector<Particle> particles = fixture.Now();
    REQUIRE_FALSE(particles.empty());
    CHECK(std::ranges::all_of(
        particles, [](const Particle& particle) { return IsNear(particle.velocity.y, -particle.age, 0.01f); }));
}

TEST_CASE("ParticleControl: invalid targets warn once")
{
    ParticleFixture fixture;
    const Entity destroyed = fixture.Add(1, MakeSystem());
    fixture.scene.DestroyEntity(destroyed);
    const Entity plain = *fixture.scene.CreateEntity(TestGuid(2));
    ParticleSystem system = MakeSystem();
    system.enabled = false;
    const Entity disabled = fixture.Add(3, system);
    const ParticleWarningCounter warnings;
    for (int i = 0; i < 100; ++i)
    {
        for (const Entity entity : {destroyed, plain, disabled})
        {
            CallAllOnUnusable({fixture.scene, entity});
        }
    }
    CHECK(warnings.count == 3);

    ParticleControl control(fixture.scene, disabled);
    disabled.Get<ParticleSystem>().enabled = true;
    CHECK(control.IsPlaying());
    CHECK(warnings.count == 3);
    disabled.Get<ParticleSystem>().enabled = false;
    control.Play();
    control.Play();
    CHECK(warnings.count == 4);
}

TEST_CASE("ParticleControl: calls do not allocate")
{
    FamilyFixture fixture(MakeSystem());
    ParticleSystem system = MakeSystem();
    system.enabled = false;
    const Entity disabled = fixture.Add(4, system);
    uint32_t emitted_count = 0;
    const auto run_frames = [&](int count) {
        for (int frame = 0; frame < count; ++frame)
        {
            ParticleControl control = fixture.Parent();
            control.Play();
            control.Emit(1);
            const bool is_running = control.IsPlaying() && control.IsEmitting();
            emitted_count += is_running ? control.GetParticleCount() : 0;
            control.Pause();
            control.Play();
            control.Clear();
            control.Stop();
            control.Stop(ALL, CLEAR);
            emitted_count += control.IsAlive() ? 1000 : 0;

            ParticleControl unusable(fixture.scene, disabled);
            unusable.Play();
            unusable.Emit(1);
            unusable.Pause();
            unusable.Clear();
            unusable.Stop();
            const bool is_usable = unusable.IsPlaying() || unusable.IsEmitting() || unusable.IsAlive();
            emitted_count += is_usable ? 1000 : unusable.GetParticleCount();
            fixture.Run();
        }
    };
    run_frames(60);
    emitted_count = 0;
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    run_frames(100);
    const uint64_t after = SDEngine::Tests::GetThreadAllocationCount();
    INFO("allocations in 100 frames: " << (after - before));
    CHECK(emitted_count == 100);
#ifdef NDEBUG
    CHECK(after - before == 0);
#endif
}
