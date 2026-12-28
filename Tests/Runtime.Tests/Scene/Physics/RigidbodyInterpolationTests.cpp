#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <memory>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "Core/Async.h"
#include "Core/FrameTiming.h"
#include "Core/TaskVoid.h"
#include "Scene/FixedStepClock.h"
#include "Scene/LocalToWorld.h"
#include "Scene/Physics/PhysicsTestScene.h"
#include "Scene/Physics/PoseInterpolation.h"
#include "Scene/SystemTestHelpers.h"

namespace
{
    using SDEngine::FrameTiming;
    using SDEngine::Quaternion;
    using SDEngine::Vector3;
    using namespace SDEngine::Scene;
    using namespace SDEngine::Tests;
    namespace Physics = SDEngine::Physics;

    constexpr float FRAME_SECONDS = 1.0f / 144.0f;
    constexpr float HALF_SQRT = 0.70710678f;
    constexpr std::array<RigidbodyInterpolation, 3> MODES{
        RigidbodyInterpolation::None, RigidbodyInterpolation::Interpolate, RigidbodyInterpolation::Extrapolate};

    // スクリプトの代わりに、段階の中から呼ぶ関数。
    struct Hooks
    {
        std::function<void()> fixed_update;
        // TransformSystem より前としか指定しないスクリプト。
        std::function<void()> before_transform;
        std::function<void()> last_simulation;
        int step_count = 0;
    };

    class HookSystem final : public ISystem
    {
      public:
        explicit HookSystem(std::function<void()> action) : action(std::move(action))
        {
        }

        void Update(SystemContext&) override
        {
            this->action();
        }

      private:
        std::function<void()> action;
    };

    SystemDesc MakeHookSystem(std::string_view name, FrameTiming timing, std::function<void()> action,
                              SystemOptions options)
    {
        return MakeDesc(
            name, timing, [action = std::move(action)] { return std::make_unique<HookSystem>(action); },
            std::move(options));
    }

    std::vector<SystemDesc> MakeHookSystems(Hooks& hooks)
    {
        const auto call = [](const std::function<void()>& hook) {
            if (hook)
            {
                hook();
            }
        };
        return {MakeHookSystem("StepCountTestSystem", FrameTiming::FixedUpdate,
                               [&hooks, call] {
                                   ++hooks.step_count;
                                   call(hooks.fixed_update);
                               },
                               {}),
                MakeHookSystem("CameraReadTestSystem", FrameTiming::Simulation,
                               [&hooks, call] { call(hooks.before_transform); }, {.before = {"TransformSystem"}}),
                MakeHookSystem("LastSimulationTestSystem", FrameTiming::Simulation,
                               [&hooks, call] { call(hooks.last_simulation); },
                               {.after = {"TransformSystem"}, .runs_last = true})};
    }

    struct Fixture
    {
        Fixture() : test(MakeHookSystems(this->hooks))
        {
        }

        // 半径 0.5 の、重力も減衰も無い球。
        Entity AddBall(Entity entity, RigidbodyInterpolation mode)
        {
            entity.Add(SphereCollider{});
            Rigidbody rigidbody;
            rigidbody.use_gravity = false;
            rigidbody.angular_damping = 0.0f;
            rigidbody.interpolate = mode;
            entity.Add(rigidbody);
            return entity;
        }

        Entity AddBall(const Vector3& position, RigidbodyInterpolation mode)
        {
            return this->AddBall(this->test.Create("Ball", position), mode);
        }

        [[nodiscard]] Physics::BodyPose BodyPose(Entity entity)
        {
            return this->test.GetWorld().GetBodyPose(this->test.Body(entity));
        }

        // 体を作る 1 刻み。このあとから数える。ためた時間は 0 になる。
        void CreateBodies()
        {
            this->test.Step();
            this->hooks.step_count = 0;
        }

        [[nodiscard]] const FixedStepClock& Clock()
        {
            return this->test.GetRunner().GetFixedStepClock();
        }

        // hooks は、システムが参照するので先に作る。
        Hooks hooks;
        PhysicsTestScene test;
    };

    Physics::BodyPose LocalPose(Entity entity)
    {
        const Transform& transform = entity.Read<Transform>();
        return {transform.local_position, transform.local_rotation};
    }

    // Z 軸だけで回る回転の、小さい角度。
    float AngleZ(const Quaternion& from, const Quaternion& to)
    {
        const auto angle = [](const Quaternion& rotation) { return 2.0f * std::atan2(rotation.z, rotation.w); };
        return std::remainder(angle(to) - angle(from), 2.0f * std::numbers::pi_v<float>);
    }

    SDEngine::TaskVoid RepeatOnFixedUpdate(int count, std::function<void()> action)
    {
        for (int index = 0; index < count; ++index)
        {
            co_await SDEngine::Async::WaitForTiming(FrameTiming::FixedUpdate);
            action();
        }
    }
}

TEST_CASE("physics interpolation: interpolate moves the same distance every frame")
{
    Fixture fixture;
    const Entity ball = fixture.AddBall(Vector3{}, RigidbodyInterpolation::Interpolate);
    fixture.CreateBodies();
    fixture.test.SetVelocity(ball, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f});
    int checked = 0;
    for (int frame = 0; frame < 288; ++frame)
    {
        CAPTURE(frame);
        const bool is_started = fixture.hooks.step_count >= 2;
        const Physics::BodyPose before = LocalPose(ball);
        fixture.test.RunFrame(FRAME_SECONDS);
        const Physics::BodyPose after = LocalPose(ball);
        CHECK(ball.Read<LocalToWorld>().matrix._41 == after.position.x);
        if (is_started)
        {
            ++checked;
            CHECK(IsNear(after.position.x - before.position.x, FRAME_SECONDS, FRAME_SECONDS * 0.01f));
            CHECK(IsNear(AngleZ(before.rotation, after.rotation), FRAME_SECONDS, FRAME_SECONDS * 0.01f));
        }
    }
    CHECK(checked > 270);
}

TEST_CASE("physics interpolation: interpolate takes the short way at a constant speed")
{
    const Quaternion quarter{0.0f, 0.0f, HALF_SQRT, HALF_SQRT};
    Physics::BodyPose previous;
    Physics::BodyPose current{{4.0f, 0.0f, 0.0f}, quarter};
    Quaternion expected{0.0f, 0.0f, 0.195090f, 0.980785f};
    SUBCASE("same sign")
    {
    }
    SUBCASE("opposite sign")
    {
        current.rotation = {-0.0f, -0.0f, -HALF_SQRT, -HALF_SQRT};
    }
    SUBCASE("same rotation")
    {
        previous.rotation = quarter;
        expected = quarter;
    }
    const Physics::BodyPose result = InterpolatePose(previous, current, 0.25f);
    CHECK(IsNear(result.position, {1.0f, 0.0f, 0.0f}, 1.0e-5f));
    CHECK(IsNearRotation(result.rotation, expected, 1.0e-5f));
}

TEST_CASE("physics interpolation: none moves only on steps")
{
    Fixture fixture;
    const Entity ball = fixture.AddBall(Vector3{}, RigidbodyInterpolation::None);
    fixture.CreateBodies();
    fixture.test.SetVelocity(ball, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f});
    int still_frames = 0;
    for (int frame = 0; frame < 288; ++frame)
    {
        CAPTURE(frame);
        const int steps_before = fixture.hooks.step_count;
        const float before = LocalPose(ball).position.x;
        fixture.test.RunFrame(FRAME_SECONDS);
        const float moved = LocalPose(ball).position.x - before;
        if (fixture.hooks.step_count == steps_before)
        {
            ++still_frames;
            CHECK(moved == 0.0f);
        }
        else
        {
            CHECK(IsNear(moved, 0.02f, 1.0e-5f));
        }
    }
    CHECK(still_frames >= 144);
}

TEST_CASE("physics interpolation: extrapolate adds velocity times accumulated time")
{
    Fixture fixture;
    const Entity ball = fixture.AddBall(Vector3{}, RigidbodyInterpolation::Extrapolate);
    ball.Get<Rigidbody>().use_gravity = true;
    fixture.CreateBodies();
    fixture.test.SetVelocity(ball, {1.0f, 2.0f, 0.0f});
    int long_frames = 0;
    for (int frame = 0; frame < 100; ++frame)
    {
        CAPTURE(frame);
        fixture.test.RunFrame(FRAME_SECONDS);
        const float seconds = fixture.Clock().GetAccumulatedSeconds();
        long_frames += seconds > 0.01f ? 1 : 0;
        const Vector3 position = fixture.BodyPose(ball).position;
        const Vector3 velocity = fixture.test.GetVelocity(ball).linear;
        CHECK(IsNear(
            LocalPose(ball).position,
            {position.x + velocity.x * seconds, position.y + velocity.y * seconds, position.z + velocity.z * seconds},
            1.0e-4f));
    }
    CHECK(long_frames >= 1);
}

TEST_CASE("physics interpolation: extrapolate rotates around the center of mass")
{
    const Physics::BodyPose result =
        ExtrapolatePose(Physics::BodyPose{}, Physics::BodyVelocity{{}, {0.0f, 0.0f, std::numbers::pi_v<float> * 0.5f}},
                        {1.0f, 0.0f, 0.0f}, 1.0f);
    CHECK(IsNear(result.position, {1.0f, -1.0f, 0.0f}, 1.0e-5f));
    CHECK(IsNearRotation(result.rotation, {0.0f, 0.0f, HALF_SQRT, HALF_SQRT}, 1.0e-5f));
}

TEST_CASE("physics interpolation: the simulation does not depend on the mode")
{
    struct State
    {
        Physics::BodyPose pose;
        Physics::BodyVelocity velocity;
    };
    const auto simulate = [](RigidbodyInterpolation mode) {
        Fixture fixture;
        static_cast<void>(fixture.test.AddFloor());
        std::vector<Entity> boxes;
        for (int index = 0; index < 20; ++index)
        {
            const Entity box = fixture.test.AddBox("Box", {static_cast<float>(index % 5) * 1.2f - 2.4f,
                                                           1.5f + static_cast<float>(index) * 0.4f,
                                                           static_cast<float>(index / 5) * 1.2f - 1.8f});
            box.Get<Transform>().local_rotation = AxisAngle({1.0f, 0.0f, 1.0f}, static_cast<float>(index) * 17.0f);
            box.Get<Rigidbody>().interpolate = mode;
            boxes.push_back(box);
        }
        while (fixture.hooks.step_count < 200)
        {
            fixture.test.RunFrame(FRAME_SECONDS);
        }
        CHECK(fixture.hooks.step_count == 200);
        std::vector<State> states;
        for (const Entity box : boxes)
        {
            states.push_back({fixture.BodyPose(box), fixture.test.GetVelocity(box)});
        }
        return states;
    };
    const std::vector<State> none = simulate(RigidbodyInterpolation::None);
    for (const RigidbodyInterpolation mode : {RigidbodyInterpolation::Interpolate, RigidbodyInterpolation::Extrapolate})
    {
        CAPTURE(static_cast<int>(mode));
        CHECK(std::ranges::equal(simulate(mode), none, IsSameBits<State>));
    }
}

TEST_CASE("physics interpolation: a written transform moves the body")
{
    Fixture fixture;
    const Entity ball = fixture.AddBall(Vector3{}, RigidbodyInterpolation::Interpolate);
    fixture.CreateBodies();
    fixture.test.SetVelocity(ball, {1.0f, 0.0f, 0.0f});
    fixture.test.RunFrame(0.045f);
    REQUIRE(fixture.hooks.step_count == 2);
    bool is_pending = false;
    const auto write = [&] {
        if (is_pending)
        {
            fixture.test.Local(ball).local_position.x = 10.0f;
            is_pending = false;
        }
    };
    SUBCASE("simulation")
    {
        fixture.hooks.last_simulation = write;
        is_pending = true;
        fixture.test.RunFrame(0.004f);
        CHECK(LocalPose(ball).position.x == 10.0f);
        fixture.test.RunFrame(0.004f);
        CHECK(LocalPose(ball).position.x == 10.0f);
        REQUIRE(fixture.hooks.step_count == 2);
        fixture.test.RunFrame(0.009f);
    }
    SUBCASE("fixed update")
    {
        fixture.hooks.fixed_update = write;
        is_pending = true;
        fixture.test.RunFrame(0.017f);
    }
    REQUIRE(fixture.hooks.step_count == 3);
    CHECK(IsNear(fixture.BodyPose(ball).position.x, 10.02f, 1.0e-4f));
    CHECK(IsNear(fixture.test.GetVelocity(ball).linear, {1.0f, 0.0f, 0.0f}, 1.0e-5f));
    for (int frame = 0; frame < 4; ++frame)
    {
        CAPTURE(frame);
        const float x = LocalPose(ball).position.x;
        CHECK(x >= 10.0f);
        CHECK(x <= 10.0201f);
        fixture.test.RunFrame(0.004f);
        REQUIRE(fixture.hooks.step_count == 3);
    }
}

TEST_CASE("physics interpolation: fixed update scripts read the physics pose")
{
    Fixture fixture;
    const Entity ball = fixture.AddBall(Vector3{}, RigidbodyInterpolation::Interpolate);
    fixture.CreateBodies();
    fixture.test.SetVelocity(ball, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f});
    int checked = 0;
    fixture.hooks.fixed_update = [&] {
        ++checked;
        CHECK(IsSameBits(LocalPose(ball), fixture.BodyPose(ball)));
    };
    for (int frame = 0; frame < 100; ++frame)
    {
        fixture.test.RunFrame(FRAME_SECONDS);
    }
    CHECK(checked >= 30);
}

TEST_CASE("physics interpolation: a fixed update wait reads the physics pose")
{
    const auto run = [](RigidbodyInterpolation mode, const std::function<void(Fixture&, Entity)>& action) {
        Fixture fixture;
        const Entity ball = fixture.AddBall(Vector3{}, mode);
        fixture.CreateBodies();
        fixture.test.SetVelocity(ball, {1.0f, 0.0f, 0.0f});
        int resumed = 0;
        bool is_started = false;
        while (fixture.hooks.step_count < 12)
        {
            fixture.test.RunFrame(FRAME_SECONDS);
            if (!is_started && fixture.hooks.step_count == 2)
            {
                is_started = true;
                RepeatOnFixedUpdate(10, [&] {
                    ++resumed;
                    action(fixture, ball);
                }).Forget();
            }
        }
        CHECK(resumed == 10);
        return fixture.BodyPose(ball);
    };
    SUBCASE("read")
    {
        static_cast<void>(run(RigidbodyInterpolation::Interpolate, [](Fixture& fixture, Entity ball) {
            CHECK(IsSameBits(LocalPose(ball), fixture.BodyPose(ball)));
        }));
    }
    SUBCASE("add")
    {
        const auto add = [](Fixture& fixture, Entity ball) { fixture.test.Local(ball).local_position.x += 0.1f; };
        const Physics::BodyPose none = run(RigidbodyInterpolation::None, add);
        const Physics::BodyPose interpolated = run(RigidbodyInterpolation::Interpolate, add);
        CHECK(IsNear(none.position.x, 1.24f, 1.0e-4f));
        CHECK(IsSameBits(none, interpolated));
    }
}

TEST_CASE("physics interpolation: simulation scripts read the display pose")
{
    Fixture fixture;
    const Entity ball = fixture.AddBall(Vector3{}, RigidbodyInterpolation::Interpolate);
    fixture.CreateBodies();
    fixture.test.SetVelocity(ball, {1.0f, 0.0f, 0.0f});
    Physics::BodyPose read;
    Physics::BodyPose shown;
    fixture.hooks.before_transform = [&] { read = LocalPose(ball); };
    fixture.hooks.last_simulation = [&] { shown = LocalPose(ball); };
    for (int frame = 0; frame < 100; ++frame)
    {
        CAPTURE(frame);
        const bool is_started = fixture.hooks.step_count >= 2;
        const float before = read.position.x;
        fixture.test.RunFrame(FRAME_SECONDS);
        CHECK(IsSameBits(read, shown));
        if (is_started)
        {
            CHECK(IsNear(read.position.x - before, FRAME_SECONDS, FRAME_SECONDS * 0.01f));
        }
    }
}

TEST_CASE("physics interpolation: two steps in one frame")
{
    Fixture fixture;
    const Entity ball = fixture.AddBall(Vector3{}, RigidbodyInterpolation::Interpolate);
    fixture.CreateBodies();
    fixture.test.SetVelocity(ball, {1.0f, 0.0f, 0.0f});
    fixture.test.RunFrame(0.05f);
    CHECK(fixture.hooks.step_count == 2);
    CHECK(IsNear(LocalPose(ball).position.x, 0.03f, 1.0e-5f));
}

TEST_CASE("physics interpolation: a child body keeps its world position")
{
    Fixture fixture;
    const Entity parent = fixture.AddBall(Vector3{}, RigidbodyInterpolation::Interpolate);
    const Entity child = fixture.AddBall(fixture.test.CreateChild(parent, "Child", {0.0f, 3.0f, 0.0f}),
                                         RigidbodyInterpolation::Interpolate);
    Rigidbody& rigidbody = child.Get<Rigidbody>();
    SUBCASE("none")
    {
        rigidbody.interpolate = RigidbodyInterpolation::None;
    }
    SUBCASE("kinematic")
    {
        rigidbody.is_kinematic = true;
    }
    SUBCASE("frozen")
    {
        rigidbody.freeze_position_x = true;
        rigidbody.freeze_position_y = true;
        rigidbody.freeze_position_z = true;
        rigidbody.freeze_rotation_x = true;
        rigidbody.freeze_rotation_y = true;
        rigidbody.freeze_rotation_z = true;
    }
    fixture.CreateBodies();
    fixture.test.SetVelocity(parent, {1.0f, 0.0f, 0.0f});
    for (int frame = 0; frame < 60; ++frame)
    {
        CAPTURE(frame);
        fixture.test.RunFrame(FRAME_SECONDS);
        CHECK(IsNear(fixture.test.World(child), {0.0f, 3.0f, 0.0f}, 1.0e-4f));
    }
    CHECK(fixture.test.World(parent).x > 0.3f);
}

TEST_CASE("physics interpolation: an entity between two bodies is included")
{
    Fixture fixture;
    SUBCASE("scaled parent and a plain entity")
    {
        const Entity parent = fixture.AddBall(fixture.test.Create("Parent", {}, {}, {2.0f, 2.0f, 2.0f}),
                                              RigidbodyInterpolation::Interpolate);
        const Entity middle =
            fixture.test.CreateChild(parent, "Middle", {1.0f, 0.0f, 0.0f}, AxisAngle({0.0f, 0.0f, 1.0f}, 30.0f));
        // ワールドの (5,0,0) は、Middle の原点 (2,0,0) から X に 3。30 度と拡大 2 を戻した値。
        const Entity child =
            fixture.AddBall(fixture.test.CreateChild(middle, "Child",
                                                     {1.5f * std::cos(std::numbers::pi_v<float> / 6.0f), -0.75f, 0.0f}),
                            RigidbodyInterpolation::None);
        REQUIRE(IsNear(fixture.test.World(child), {5.0f, 0.0f, 0.0f}, 1.0e-5f));
        fixture.CreateBodies();
        fixture.test.SetVelocity(parent, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f});
        for (int frame = 0; frame < 60; ++frame)
        {
            CAPTURE(frame);
            fixture.test.RunFrame(FRAME_SECONDS);
            CHECK(IsNear(fixture.test.World(child), {5.0f, 0.0f, 0.0f}, 1.0e-4f));
        }
    }
    SUBCASE("parent without interpolation")
    {
        const Entity parent = fixture.AddBall(Vector3{}, RigidbodyInterpolation::None);
        const Entity child = fixture.AddBall(fixture.test.CreateChild(parent, "Child", {5.0f, 0.0f, 0.0f}),
                                             RigidbodyInterpolation::Interpolate);
        fixture.CreateBodies();
        fixture.test.SetVelocity(parent, {1.0f, 0.0f, 0.0f});
        fixture.test.SetVelocity(child, {0.0f, 1.0f, 0.0f});
        for (int frame = 0; frame < 60; ++frame)
        {
            CAPTURE(frame);
            fixture.test.RunFrame(FRAME_SECONDS);
            CHECK(IsNear(fixture.test.World(child).x, 5.0f, 1.0e-4f));
        }
        CHECK(fixture.test.World(child).y > 0.3f);
    }
}

TEST_CASE("physics interpolation: an entity without a transform passes the display pose")
{
    Fixture fixture;
    const Entity parent = fixture.AddBall(Vector3{}, RigidbodyInterpolation::Interpolate);
    const Entity middle = fixture.test.CreateChild(parent, "Middle", {});
    const Entity child =
        fixture.AddBall(fixture.test.CreateChild(middle, "Child", {0.0f, 3.0f, 0.0f}), RigidbodyInterpolation::None);
    middle.Remove<Transform>();
    fixture.CreateBodies();
    fixture.test.SetVelocity(parent, {1.0f, 0.0f, 0.0f});
    for (int frame = 0; frame < 60; ++frame)
    {
        CAPTURE(frame);
        fixture.test.RunFrame(FRAME_SECONDS);
        CHECK(IsNear(LocalPose(parent).position.x + LocalPose(child).position.x, 0.0f, 1.0e-4f));
    }
    CHECK(LocalPose(parent).position.x > 0.3f);
}

TEST_CASE("physics interpolation: a moved parent carries the body")
{
    Fixture fixture;
    const Entity parent = fixture.test.Create("Parent", {});
    const Entity child =
        fixture.AddBall(fixture.test.CreateChild(parent, "Child", {}), RigidbodyInterpolation::Interpolate);
    fixture.CreateBodies();
    fixture.test.SetVelocity(child, {1.0f, 0.0f, 0.0f});
    fixture.test.RunFrame(0.045f);
    REQUIRE(fixture.hooks.step_count == 2);
    fixture.test.Local(parent).local_position.y += 5.0f;
    fixture.test.RunFrame(0.005f);
    REQUIRE(fixture.hooks.step_count == 2);
    CHECK(IsNear(fixture.test.World(child).y, 5.0f, 1.0e-5f));
    fixture.test.RunFrame(0.012f);
    REQUIRE(fixture.hooks.step_count == 3);
    CHECK(IsNear(fixture.BodyPose(child).position.y, 5.0f, 1.0e-5f));
}

TEST_CASE("physics interpolation: turning it off returns to the step pose")
{
    Fixture fixture;
    const Entity ball = fixture.AddBall(Vector3{}, RigidbodyInterpolation::Interpolate);
    fixture.CreateBodies();
    fixture.test.SetVelocity(ball, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f});
    fixture.test.RunFrame(0.045f);
    CHECK_FALSE(IsNear(LocalPose(ball).position, fixture.BodyPose(ball).position, 1.0e-3f));
    ball.Get<Rigidbody>().interpolate = RigidbodyInterpolation::None;
    fixture.test.RunFrame(0.005f);
    REQUIRE(fixture.hooks.step_count == 2);
    CHECK(IsNear(LocalPose(ball).position, fixture.BodyPose(ball).position, 1.0e-5f));
    CHECK(IsNearRotation(LocalPose(ball).rotation, fixture.BodyPose(ball).rotation, 1.0e-5f));
}

TEST_CASE("physics interpolation: a sleeping body is not written")
{
    for (const RigidbodyInterpolation mode : MODES)
    {
        CAPTURE(static_cast<int>(mode));
        Fixture fixture;
        std::optional<Entity> target;
        SUBCASE("asleep on the floor")
        {
            static_cast<void>(fixture.test.AddFloor());
            target = fixture.test.AddBox("Box", {0.0f, 0.5f, 0.0f});
            target->Get<Rigidbody>().interpolate = mode;
            fixture.test.Step(200);
            REQUIRE(fixture.test.GetWorld().IsBodySleeping(fixture.test.Body(*target)));
        }
        SUBCASE("at rest under a turned parent")
        {
            const Entity parent =
                fixture.test.Create("Parent", {}, AxisAngle({0.0f, 1.0f, 0.0f}, 30.0f), {2.0f, 2.0f, 2.0f});
            target = fixture.AddBall(
                fixture.test.CreateChild(parent, "Child", {0.1f, 0.2f, 0.3f}, AxisAngle({1.0f, 0.0f, 0.0f}, 20.0f)),
                mode);
            fixture.test.Step();
        }
        fixture.hooks.step_count = 0;
        const uint64_t revision = target->GetRevision();
        const Transform transform = target->Read<Transform>();
        for (int frame = 0; frame < 10; ++frame)
        {
            fixture.test.RunFrame(FRAME_SECONDS);
        }
        CHECK(fixture.hooks.step_count == 3);
        CHECK(target->GetRevision() == revision);
        CHECK(IsSameBits(target->Read<Transform>(), transform));
    }
}

TEST_CASE("physics interpolation: a destroyed entity is skipped")
{
    Fixture fixture;
    const Entity destroyed = fixture.AddBall(Vector3{}, RigidbodyInterpolation::Interpolate);
    const Entity kept = fixture.AddBall(Vector3{0.0f, 5.0f, 0.0f}, RigidbodyInterpolation::Interpolate);
    fixture.CreateBodies();
    fixture.test.SetVelocity(destroyed, {1.0f, 0.0f, 0.0f});
    fixture.test.SetVelocity(kept, {1.0f, 0.0f, 0.0f});
    fixture.test.RunFrame(0.045f);
    REQUIRE(fixture.hooks.step_count == 2);
    fixture.hooks.last_simulation = [&] { fixture.test.GetScene().Destroy(destroyed.GetGuid()); };
    fixture.test.RunFrame(0.004f);
    fixture.hooks.last_simulation = nullptr;
    fixture.test.GetScene().FlushEntityCommands([](std::string_view) { return std::nullopt; });
    REQUIRE_FALSE(destroyed.IsValid());

    fixture.test.RunFrame(0.004f);
    REQUIRE(fixture.hooks.step_count == 2);
    CHECK(fixture.test.GetWorld().GetBodyCount() == 2);
    const float before = fixture.BodyPose(kept).position.x;
    fixture.test.RunFrame(0.009f);
    REQUIRE(fixture.hooks.step_count == 3);
    CHECK(fixture.test.GetWorld().GetBodyCount() == 1);
    CHECK(IsNear(fixture.BodyPose(kept).position.x - before, 0.02f, 1.0e-5f));
}

TEST_CASE("physics interpolation: a new parent does not add the display offset")
{
    Fixture fixture;
    const Entity ball = fixture.AddBall(Vector3{}, RigidbodyInterpolation::Interpolate);
    const Entity parent = fixture.test.Create("Parent", {0.0f, 3.0f, 0.0f});
    fixture.CreateBodies();
    fixture.test.SetVelocity(ball, {1.0f, 0.0f, 0.0f});
    fixture.test.RunFrame(0.05f);
    REQUIRE(fixture.hooks.step_count == 2);
    REQUIRE(fixture.test.GetScene().SetParent(ball, parent, 0).has_value());
    fixture.test.RunFrame(0.005f);
    REQUIRE(fixture.hooks.step_count == 2);
    CHECK(IsNear(LocalPose(ball).position.x, 0.04f, 1.0e-5f));
    CHECK(IsNear(fixture.test.World(ball).y, 3.0f, 1.0e-5f));
    fixture.test.RunFrame(0.01f);
    REQUIRE(fixture.hooks.step_count == 3);
    CHECK(IsNear(fixture.BodyPose(ball).position, {0.06f, 3.0f, 0.0f}, 1.0e-5f));
}

TEST_CASE("physics interpolation: steady frames do not allocate")
{
    Fixture fixture;
    std::vector<Entity> boxes;
    for (int index = 0; index < 100; ++index)
    {
        const Entity box = fixture.test.AddBox(
            "Box", {static_cast<float>(index % 10) * 3.0f, 0.0f, static_cast<float>(index / 10) * 3.0f});
        box.Get<Rigidbody>().use_gravity = false;
        box.Get<Rigidbody>().interpolate = RigidbodyInterpolation::Interpolate;
        boxes.push_back(box);
    }
    fixture.CreateBodies();
    for (const Entity box : boxes)
    {
        fixture.test.SetVelocity(box, {0.0f, 1.0f, 0.0f});
    }
    fixture.test.Step(60);
    const float start = LocalPose(boxes.front()).position.y;
    const uint64_t before = GetThreadAllocationCount();
    for (int frame = 0; frame < 200; ++frame)
    {
        fixture.test.RunFrame(FRAME_SECONDS);
    }
    const uint64_t after = GetThreadAllocationCount();
    CHECK(LocalPose(boxes.front()).position.y > start + 1.0f);
#ifdef NDEBUG
    // Debug では、標準ライブラリの検査が確保するので、Release だけで数える。
    CHECK(after == before);
#else
    static_cast<void>(before);
    static_cast<void>(after);
#endif
}
