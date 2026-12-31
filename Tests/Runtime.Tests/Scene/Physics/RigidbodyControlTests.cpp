#include <array>
#include <functional>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <Windows.h>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "Scene/Physics/PhysicsTestScene.h"
#include "Scene/Physics/RigidbodyControl.h"

namespace
{
    using SDEngine::Quaternion;
    using SDEngine::Vector3;
    using namespace SDEngine::Scene;
    using namespace SDEngine::Tests;

    constexpr float TOLERANCE = 0.001f;
    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
    constexpr float POSITIVE_INFINITY = std::numeric_limits<float>::infinity();
    constexpr Vector3 UP{0.0f, 1.0f, 0.0f};

    // 重力も減衰も無い Rigidbody。
    [[nodiscard]] Rigidbody MakeFree(float mass = 1.0f, bool is_kinematic = false)
    {
        return Rigidbody{.mass = mass, .angular_damping = 0.0f, .use_gravity = false, .is_kinematic = is_kinematic};
    }

    void Freeze(Rigidbody& rigidbody, const std::array<bool, 3>& position, const std::array<bool, 3>& rotation)
    {
        rigidbody.freeze_position_x = position[0];
        rigidbody.freeze_position_y = position[1];
        rigidbody.freeze_position_z = position[2];
        rigidbody.freeze_rotation_x = rotation[0];
        rigidbody.freeze_rotation_y = rotation[1];
        rigidbody.freeze_rotation_z = rotation[2];
    }

    class ControlScene : public PhysicsTestScene
    {
      public:
        // 大きさ 1 の箱。体は、次の刻みでできる。
        [[nodiscard]] Entity Add(const Rigidbody& rigidbody, const Vector3& position = {},
                                 const Quaternion& rotation = {}, const Vector3& size = {1.0f, 1.0f, 1.0f})
        {
            const Entity entity = this->Create("Box", position, rotation);
            BoxCollider collider;
            collider.size = size;
            entity.Add(collider);
            entity.Add(rigidbody);
            return entity;
        }

        // 体ができるまで 1 刻み進める。
        [[nodiscard]] Entity AddStepped(const Rigidbody& rigidbody, const Vector3& position = {},
                                        const Quaternion& rotation = {}, const Vector3& size = {1.0f, 1.0f, 1.0f})
        {
            const Entity entity = this->Add(rigidbody, position, rotation, size);
            this->Step();
            return entity;
        }

        [[nodiscard]] RigidbodyControl Control(Entity entity)
        {
            return RigidbodyControl(this->GetScene(), entity);
        }

        void CheckAt(Entity entity, const Vector3& position, const Vector3& velocity, float tolerance = TOLERANCE)
        {
            const Vector3 actual = this->World(entity);
            const Vector3 linear = this->Control(entity).GetLinearVelocity();
            CAPTURE(actual.x);
            CAPTURE(actual.y);
            CAPTURE(actual.z);
            CAPTURE(linear.x);
            CAPTURE(linear.y);
            CAPTURE(linear.z);
            CHECK(IsNear(actual, position, tolerance));
            CHECK(IsNear(linear, velocity, tolerance));
        }
    };

    void SetKinematic(Entity entity, bool is_kinematic)
    {
        entity.Get<Rigidbody>().is_kinematic = is_kinematic;
    }

    struct ModeCase
    {
        ForceMode mode;
        Vector3 expected;
    };

    // Kinematic の固定の 4 つの形と、原点から MovePosition (1,2,0)、MoveRotation Y 30 度で着いた値。
    struct FreezeCase
    {
        std::array<bool, 3> position;
        std::array<bool, 3> rotation;
        Vector3 arrived;
        Vector3 velocity;
        float angular_y;
        // 着いてすぐ Kinematic をやめ、もう 1 刻み進めた値。
        Vector3 released;
        float released_degrees;
    };

    const std::array<FreezeCase, 4> FREEZE_CASES{{
        {{true, false, false},
         {false, true, false},
         {0.0f, 2.0f, 0.0f},
         {0.0f, 100.0f, 0.0f},
         0.0f,
         {0.0f, 4.0f, 0.0f},
         30.0f},
        {{true, true, true}, {false, false, false}, {}, {}, 26.18f, {}, 60.0f},
        {{false, false, false},
         {true, true, true},
         {1.0f, 2.0f, 0.0f},
         {50.0f, 100.0f, 0.0f},
         0.0f,
         {2.0f, 4.0f, 0.0f},
         30.0f},
        {{true, true, true}, {true, true, true}, {}, {}, 0.0f, {}, 30.0f},
    }};

    // 全部の書く関数。引数は、力や速度や位置に使う値。
    void CallAll(RigidbodyControl control, const Vector3& value, const Quaternion& rotation)
    {
        control.AddForce(value);
        control.AddTorque(value);
        control.AddForceAtPosition(value, {});
        control.AddForceAtPosition({1.0f, 0.0f, 0.0f}, value);
        control.SetLinearVelocity(value);
        control.SetAngularVelocity(value);
        control.MovePosition(value);
        control.MoveRotation(rotation);
    }
}

TEST_CASE("rigidbody control: four force modes")
{
    bool has_body = true;
    SUBCASE("体を作ったあと")
    {
    }
    SUBCASE("体がまだ無いとき")
    {
        has_body = false;
    }
    for (const ModeCase& mode :
         {ModeCase{ForceMode::Force, {0.1f, 0.0f, 0.0f}}, ModeCase{ForceMode::Acceleration, {0.2f, 0.0f, 0.0f}},
          ModeCase{ForceMode::Impulse, {5.0f, 0.0f, 0.0f}}, ModeCase{ForceMode::VelocityChange, {10.0f, 0.0f, 0.0f}}})
    {
        CAPTURE(static_cast<int>(mode.mode));
        ControlScene test;
        const Entity box = has_body ? test.AddStepped(MakeFree(2.0f)) : test.Add(MakeFree(2.0f));
        test.Control(box).AddForce({10.0f, 0.0f, 0.0f}, mode.mode);
        CHECK(test.Control(box).GetLinearVelocity() == Vector3{});
        test.Step();
        CHECK(IsNear(test.Control(box).GetLinearVelocity(), mode.expected, TOLERANCE));
        test.Step();
        CHECK(IsNear(test.Control(box).GetLinearVelocity(), mode.expected, TOLERANCE));
    }
}

TEST_CASE("rigidbody control: torque modes")
{
    for (const ModeCase& mode :
         {ModeCase{ForceMode::Force, {0.00923f, 0.012f, 0.024f}}, ModeCase{ForceMode::Impulse, {0.46154f, 0.6f, 1.2f}},
          ModeCase{ForceMode::VelocityChange, {1.0f, 1.0f, 1.0f}},
          ModeCase{ForceMode::Acceleration, {0.02f, 0.02f, 0.02f}}})
    {
        CAPTURE(static_cast<int>(mode.mode));
        ControlScene test;
        const Entity box = test.AddStepped(MakeFree(2.0f), {}, {}, {1.0f, 2.0f, 3.0f});
        test.Control(box).AddTorque({1.0f, 1.0f, 1.0f}, mode.mode);
        test.Step();
        CHECK(IsNear(test.Control(box).GetAngularVelocity(), mode.expected, 0.0001f));
    }
}

TEST_CASE("rigidbody control: a force off the center turns the body")
{
    struct OffsetCase
    {
        ForceMode mode;
        float speed;
        float spin;
        bool has_body = true;
        Vector3 point{3.5f, 0.0f, 0.0f};
    };
    for (const OffsetCase& offset :
         {OffsetCase{ForceMode::Force, 0.01f, 0.03f}, OffsetCase{ForceMode::Impulse, 0.5f, 1.5f},
          OffsetCase{ForceMode::VelocityChange, 1.0f, 0.5f}, OffsetCase{ForceMode::Acceleration, 0.02f, 0.01f},
          OffsetCase{ForceMode::Impulse, 0.5f, 1.5f, false},
          OffsetCase{ForceMode::Impulse, 0.5f, 0.0f, true, {3.0f, 0.0f, 0.0f}},
          OffsetCase{ForceMode::Impulse, 0.5f, 0.0f, false, {3.0f, 0.0f, 0.0f}}})
    {
        CAPTURE(static_cast<int>(offset.mode));
        CAPTURE(offset.has_body);
        ControlScene test;
        const Vector3 position{3.0f, 0.0f, 0.0f};
        const Entity box =
            offset.has_body ? test.AddStepped(MakeFree(2.0f), position) : test.Add(MakeFree(2.0f), position);
        test.Control(box).AddForceAtPosition(UP, offset.point, offset.mode);
        test.Step();
        CHECK(IsNear(test.Control(box).GetLinearVelocity(), {0.0f, offset.speed, 0.0f}, 0.0001f));
        CHECK(IsNear(test.Control(box).GetAngularVelocity(), {0.0f, 0.0f, offset.spin}, 0.0001f));
    }
}

TEST_CASE("rigidbody control: forces add up until the step")
{
    ControlScene test;
    const Entity box = test.AddStepped(MakeFree());
    test.Control(box).AddForce({1.0f, 0.0f, 0.0f}, ForceMode::VelocityChange);
    test.RunFrame(0.004f);
    test.Control(box).AddForce({1.0f, 0.0f, 0.0f}, ForceMode::VelocityChange);
    test.Control(box).SetLinearVelocity({0.0f, 3.0f, 0.0f});
    CHECK(test.Control(box).GetLinearVelocity() == Vector3{0.0f, 3.0f, 0.0f});
    test.Step();
    CHECK(IsNear(test.Control(box).GetLinearVelocity(), {2.0f, 3.0f, 0.0f}, TOLERANCE));
}

TEST_CASE("rigidbody control: damping applies after the force")
{
    ControlScene test;
    Rigidbody rigidbody = MakeFree();
    rigidbody.linear_damping = 2.0f;
    const Entity box = test.AddStepped(rigidbody);
    test.Control(box).AddForce({10.0f, 0.0f, 0.0f}, ForceMode::VelocityChange);
    test.Step();
    CHECK(IsNear(test.Control(box).GetLinearVelocity(), {9.6f, 0.0f, 0.0f}, TOLERANCE));
}

TEST_CASE("rigidbody control: a moved floor carries the box")
{
    bool uses_move = true;
    SUBCASE("MovePosition")
    {
    }
    SUBCASE("Transform")
    {
        uses_move = false;
    }
    ControlScene test;
    const Entity floor = test.AddFloor();
    floor.Add(MakeFree(1.0f, true));
    const Entity box = test.AddBox("Box", {0.0f, 0.5f, 0.0f});
    test.Step(5);
    for (int step = 1; step <= 100; ++step)
    {
        const Vector3 position{0.01f * static_cast<float>(step), -0.5f, 0.0f};
        if (uses_move)
        {
            test.Control(floor).MovePosition(position);
        }
        else
        {
            test.Local(floor).local_position = position;
        }
        test.Step();
    }
    CHECK(IsNear(test.World(floor).x, 1.0f, TOLERANCE));
    const float carried = test.World(box).x;
    CAPTURE(carried);
    if (uses_move)
    {
        CHECK(carried >= 0.95f);
    }
    else
    {
        CHECK(carried < 0.01f);
    }
}

TEST_CASE("rigidbody control: a kinematic body arrives and stops")
{
    ControlScene test;
    const Entity box = test.AddStepped(MakeFree(1.0f, true));
    test.Control(box).MovePosition({100.0f, 0.0f, 0.0f});
    test.Control(box).MoveRotation(AxisAngle(UP, 170.0f));
    test.Step();
    CHECK(IsNear(test.World(box), {100.0f, 0.0f, 0.0f}, 0.01f));
    CHECK(IsNearRotation(test.Local(box).local_rotation, AxisAngle(UP, 170.0f), TOLERANCE));
    CHECK(IsNear(test.Control(box).GetLinearVelocity().x, 5000.0f, 1.0f));
    const Transform arrived = test.Local(box);
    test.Step();
    CHECK(test.Local(box).local_position == arrived.local_position);
    CHECK(IsNearRotation(test.Local(box).local_rotation, arrived.local_rotation, 0.0f));
    CHECK(test.Control(box).GetLinearVelocity() == Vector3{});
    CHECK(test.Control(box).GetAngularVelocity() == Vector3{});
}

TEST_CASE("rigidbody control: a frozen kinematic body")
{
    for (const FreezeCase& freeze : FREEZE_CASES)
    {
        CAPTURE(&freeze - FREEZE_CASES.data());
        ControlScene test;
        Rigidbody rigidbody = MakeFree(1.0f, true);
        Freeze(rigidbody, freeze.position, freeze.rotation);
        const Entity box = test.AddStepped(rigidbody);
        test.Control(box).MovePosition({1.0f, 2.0f, 0.0f});
        test.Control(box).MoveRotation(AxisAngle(UP, 30.0f));
        CHECK_FALSE(test.Control(box).IsSleeping());
        test.Step();
        test.CheckAt(box, freeze.arrived, freeze.velocity);
        CHECK(IsNearRotation(test.Local(box).local_rotation, AxisAngle(UP, 30.0f), TOLERANCE));
        CHECK(IsNear(test.Control(box).GetAngularVelocity(), {0.0f, freeze.angular_y, 0.0f}, 0.05f));
        CHECK_FALSE(test.Control(box).IsSleeping());
        for (int step = 2; step <= 3; ++step)
        {
            test.Step();
            test.CheckAt(box, freeze.arrived, {});
            CHECK(IsNearRotation(test.Local(box).local_rotation, AxisAngle(UP, 30.0f), TOLERANCE));
            CHECK(test.Control(box).GetAngularVelocity() == Vector3{});
            CHECK(test.Control(box).IsSleeping() == (step == 3));
        }
    }
}

TEST_CASE("rigidbody control: the freeze returns when kinematic is turned off")
{
    for (const FreezeCase& freeze : FREEZE_CASES)
    {
        for (const bool stops_first : {true, false})
        {
            CAPTURE(&freeze - FREEZE_CASES.data());
            CAPTURE(stops_first);
            ControlScene test;
            Rigidbody rigidbody = MakeFree(1.0f, true);
            Freeze(rigidbody, freeze.position, freeze.rotation);
            const Entity box = test.AddStepped(rigidbody);
            test.Control(box).MovePosition({1.0f, 2.0f, 0.0f});
            test.Control(box).MoveRotation(AxisAngle(UP, 30.0f));
            test.Step(stops_first ? 3 : 1);
            SetKinematic(box, false);
            if (!stops_first)
            {
                test.Step();
                CHECK(IsNear(test.World(box), freeze.released, 0.01f));
                CHECK(IsNearRotation(test.Local(box).local_rotation, AxisAngle(UP, freeze.released_degrees), 0.01f));
                continue;
            }
            test.Control(box).AddForce({1.0f, 1.0f, 1.0f}, ForceMode::VelocityChange);
            test.Step();
            const Vector3 speed{freeze.position[0] ? 0.0f : 1.0f, freeze.position[1] ? 0.0f : 1.0f,
                                freeze.position[2] ? 0.0f : 1.0f};
            const Vector3 position{freeze.arrived.x + speed.x * PHYSICS_STEP_SECONDS,
                                   freeze.arrived.y + speed.y * PHYSICS_STEP_SECONDS,
                                   freeze.arrived.z + speed.z * PHYSICS_STEP_SECONDS};
            test.CheckAt(box, position, speed);
        }
    }
}

TEST_CASE("rigidbody control: a rotation is normalized")
{
    // 長さ 2 の回転は長さで割り、全部が 0 の回転は、回転なしにする。
    Quaternion start;
    // Y 30 度の 2 倍（2 sin 15 度と 2 cos 15 度）。
    Quaternion target{0.0f, 0.5176381f, 0.0f, 1.9318517f};
    Quaternion expected = AxisAngle(UP, 30.0f);
    float kinematic_spin = 26.18f;
    SUBCASE("長さ 2")
    {
    }
    SUBCASE("全部 0")
    {
        start = AxisAngle(UP, 90.0f);
        target = {0.0f, 0.0f, 0.0f, 0.0f};
        expected = {};
        kinematic_spin = -78.54f;
    }
    for (const bool is_kinematic : {false, true})
    {
        for (const bool has_body : {false, true})
        {
            CAPTURE(is_kinematic);
            CAPTURE(has_body);
            ControlScene test;
            const Entity box = test.Add(MakeFree(1.0f, is_kinematic), {}, start);
            if (has_body)
            {
                test.Step();
            }
            test.Control(box).MoveRotation(target);
            test.Step();
            CHECK(IsNearRotation(test.Local(box).local_rotation, expected, TOLERANCE));
            const float spin = test.Control(box).GetAngularVelocity().y;
            CHECK(IsNear(spin, is_kinematic ? kinematic_spin : 0.0f, 0.05f));
        }
    }
}

TEST_CASE("rigidbody control: a written transform wins over a move")
{
    for (const bool moves_first : {true, false})
    {
        CAPTURE(moves_first);
        ControlScene test;
        const Entity box = test.AddStepped(MakeFree(1.0f, true));
        const Vector3 written{0.0f, 7.0f, 0.0f};
        if (!moves_first)
        {
            test.Local(box).local_position = written;
        }
        test.Control(box).MovePosition({5.0f, 0.0f, 0.0f});
        if (moves_first)
        {
            test.Local(box).local_position = written;
        }
        test.Step();
        test.CheckAt(box, written, {});
        test.Step();
        test.CheckAt(box, written, {});
    }
}

TEST_CASE("rigidbody control: moving a dynamic body keeps its velocity")
{
    ControlScene test;
    const Entity box = test.AddStepped(MakeFree());
    test.Control(box).SetLinearVelocity(UP);
    test.Control(box).MovePosition({1.0f, 0.0f, 0.0f});
    test.Step();
    test.CheckAt(box, {1.0f, 0.02f, 0.0f}, UP);
}

TEST_CASE("rigidbody control: a force wakes a sleeping body")
{
    ControlScene test;
    const Entity box = test.AddStepped(MakeFree());
    RigidbodyControl control = test.Control(box);
    control.Sleep();
    REQUIRE(control.IsSleeping());
    bool stays_asleep = false;
    float speed = 0.0f;
    SUBCASE("力 0")
    {
        control.AddForce({});
        stays_asleep = true;
    }
    SUBCASE("Impulse")
    {
        control.AddForce({1.0f, 0.0f, 0.0f}, ForceMode::Impulse);
        speed = 1.0f;
    }
    SUBCASE("AddTorque")
    {
        control.AddTorque({1.0f, 0.0f, 0.0f});
    }
    SUBCASE("速度に 0 を書く")
    {
        control.SetLinearVelocity({});
    }
    SUBCASE("WakeUp")
    {
        control.WakeUp();
    }
    CHECK(control.IsSleeping() == stays_asleep);
    test.Step();
    CHECK(IsNear(control.GetLinearVelocity(), {speed, 0.0f, 0.0f}, TOLERANCE));
}

TEST_CASE("rigidbody control: sleep drops the velocity and the forces")
{
    ControlScene test;
    Rigidbody rigidbody = MakeFree();
    rigidbody.use_gravity = true;
    const Entity box = test.AddStepped(rigidbody);
    RigidbodyControl control = test.Control(box);
    control.SetLinearVelocity({1.0f, 0.0f, 0.0f});
    control.AddForce({1.0f, 0.0f, 0.0f}, ForceMode::Impulse);
    control.Sleep();
    const Vector3 position = test.World(box);
    for (int step = 0; step < 3; ++step)
    {
        test.Step();
        CHECK(IsSameBits(test.World(box), position));
        CHECK(control.IsSleeping());
    }
    control.WakeUp();
    test.Step();
    CHECK(IsNear(control.GetLinearVelocity(), {0.0f, -GRAVITY_STEP_SPEED, 0.0f}, TOLERANCE));
}

TEST_CASE("rigidbody control: a fully frozen body sleeps only when told")
{
    ControlScene test;
    Rigidbody rigidbody = MakeFree();
    rigidbody.use_gravity = true;
    Freeze(rigidbody, {true, true, true}, {true, true, true});
    const Entity box = test.AddStepped(rigidbody);
    RigidbodyControl control = test.Control(box);
    test.Step(199);
    CHECK_FALSE(control.IsSleeping());
    control.Sleep();
    CHECK(control.IsSleeping());
    test.Step(3);
    CHECK(control.IsSleeping());

    bool stays_asleep = false;
    Vector3 position;
    SUBCASE("力 0")
    {
        control.AddForce({});
        stays_asleep = true;
    }
    SUBCASE("Impulse")
    {
        control.AddForce({1.0f, 0.0f, 0.0f}, ForceMode::Impulse);
    }
    SUBCASE("速度に 0 を書く")
    {
        control.SetLinearVelocity({});
    }
    SUBCASE("MovePosition")
    {
        position = {1.0f, 0.0f, 0.0f};
        control.MovePosition(position);
    }
    SUBCASE("WakeUp")
    {
        control.WakeUp();
    }
    CHECK(control.IsSleeping() == stays_asleep);
    CHECK(control.GetLinearVelocity() == Vector3{});
    test.Step();
    CHECK(control.IsSleeping() == stays_asleep);
    test.CheckAt(box, position, {});
}

TEST_CASE("rigidbody control: a kinematic body is awake only while moved")
{
    ControlScene test;
    const Entity box = test.AddStepped(MakeFree(1.0f, true));
    test.Step(2);
    RigidbodyControl control = test.Control(box);
    CHECK(control.IsSleeping());
    bool sleeps_until_step = false;
    SUBCASE("MovePosition")
    {
        control.MovePosition({1.0f, 1.0f, 1.0f});
    }
    SUBCASE("今と同じ位置")
    {
        control.MovePosition({});
    }
    SUBCASE("MoveRotation")
    {
        control.MoveRotation(AxisAngle(UP, 30.0f));
    }
    SUBCASE("Transform")
    {
        test.Local(box).local_position = UP;
        sleeps_until_step = true;
    }
    SUBCASE("5 刻み続ける")
    {
        for (int step = 1; step <= 4; ++step)
        {
            control.MovePosition({static_cast<float>(step), 0.0f, 0.0f});
            CHECK_FALSE(control.IsSleeping());
            test.Step();
            CHECK_FALSE(control.IsSleeping());
        }
        control.MovePosition({5.0f, 0.0f, 0.0f});
    }
    CHECK(control.IsSleeping() == sleeps_until_step);
    test.Step();
    CHECK_FALSE(control.IsSleeping());
    test.Step();
    CHECK_FALSE(control.IsSleeping());
    test.Step();
    CHECK(control.IsSleeping());
    test.Step();
    CHECK(control.IsSleeping());
}

TEST_CASE("rigidbody control: sleep and wake do not change a kinematic body")
{
    ControlScene test;
    const Entity box = test.AddStepped(MakeFree(1.0f, true));
    RigidbodyControl control = test.Control(box);
    control.WakeUp();
    CHECK(control.IsSleeping());
    control.AddForce({1.0f, 0.0f, 0.0f});
    CHECK(control.IsSleeping());
    box.Get<Rigidbody>().mass = 3.0f;
    test.Step();
    CHECK(control.IsSleeping());
    box.Get<BoxCollider>().size = {2.0f, 2.0f, 2.0f};
    test.Step();
    CHECK(control.IsSleeping());

    control.MovePosition({1.0f, 1.0f, 1.0f});
    control.Sleep();
    CHECK_FALSE(control.IsSleeping());
    test.Step();
    CHECK(IsNear(test.World(box), {1.0f, 1.0f, 1.0f}, TOLERANCE));
    test.Step(2);
    CHECK(control.IsSleeping());
}

TEST_CASE("rigidbody control: sleeping follows the kinematic flag at once")
{
    ControlScene test;
    const Entity box = test.AddStepped(MakeFree());
    RigidbodyControl control = test.Control(box);
    control.SetLinearVelocity(UP);
    test.Step();
    SUBCASE("起きた体")
    {
    }
    SUBCASE("Sleep した体")
    {
        control.Sleep();
    }
    SetKinematic(box, true);
    CHECK(control.IsSleeping());
    test.Step();
    CHECK(control.IsSleeping());
    SetKinematic(box, false);
    CHECK_FALSE(control.IsSleeping());
    test.Step();
    CHECK_FALSE(control.IsSleeping());
}

TEST_CASE("rigidbody control: a move follows the kinematic flag at once")
{
    ControlScene test;
    const Vector3 target{1.0f, 0.0f, 0.0f};
    SUBCASE("Dynamic を Kinematic にする")
    {
        const Entity box = test.AddStepped(MakeFree());
        test.Control(box).SetLinearVelocity(UP);
        SetKinematic(box, true);
        test.Control(box).MovePosition(target);
        test.Step();
        test.CheckAt(box, target, {50.0f, 0.0f, 0.0f}, 0.01f);
        test.Step();
        test.CheckAt(box, target, {});
    }
    SUBCASE("Kinematic をやめる")
    {
        const Entity box = test.AddStepped(MakeFree(1.0f, true));
        SetKinematic(box, false);
        test.Control(box).MovePosition(target);
        test.Step();
        test.CheckAt(box, target, {});
    }
}

TEST_CASE("rigidbody control: a force works right after kinematic is turned off")
{
    ControlScene test;
    const Entity box = test.AddStepped(MakeFree(2.0f, true));
    SetKinematic(box, false);
    RigidbodyControl control = test.Control(box);
    Vector3 expected;
    SUBCASE("Impulse")
    {
        control.AddForce({10.0f, 0.0f, 0.0f}, ForceMode::Impulse);
        expected = {5.0f, 0.0f, 0.0f};
    }
    SUBCASE("速度")
    {
        expected = {3.0f, 0.0f, 0.0f};
        control.SetLinearVelocity(expected);
        CHECK(control.GetLinearVelocity() == expected);
    }
    CHECK_FALSE(control.IsSleeping());
    test.Step();
    CHECK(IsNear(control.GetLinearVelocity(), expected, TOLERANCE));
    CHECK_FALSE(control.IsSleeping());
}

TEST_CASE("rigidbody control: a motion change drops the queued commands")
{
    ControlScene test;
    SUBCASE("力")
    {
        const Entity box = test.AddStepped(MakeFree());
        test.Control(box).AddForce({10.0f, 0.0f, 0.0f}, ForceMode::Impulse);
        SetKinematic(box, true);
        test.Step();
        SetKinematic(box, false);
        test.Step();
        test.CheckAt(box, {}, {});
    }
    SUBCASE("行き先")
    {
        const Entity box = test.AddStepped(MakeFree(1.0f, true));
        test.Control(box).MovePosition({1.0f, 0.0f, 0.0f});
        SetKinematic(box, false);
        test.Step();
        test.CheckAt(box, {}, {});
    }
    SUBCASE("着いた速度は残る")
    {
        const Entity box = test.AddStepped(MakeFree(1.0f, true));
        test.Control(box).MovePosition({1.0f, 0.0f, 0.0f});
        test.Step();
        SetKinematic(box, false);
        test.Step();
        test.CheckAt(box, {2.0f, 0.0f, 0.0f}, {50.0f, 0.0f, 0.0f}, 0.01f);
    }
}

TEST_CASE("rigidbody control: a rigidbody added to a collider works at once")
{
    ControlScene test;
    const Entity box = test.Create("Box", {});
    box.Add(BoxCollider{});
    test.Step();
    SUBCASE("Impulse")
    {
        box.Add(MakeFree());
        test.Control(box).AddForce({10.0f, 0.0f, 0.0f}, ForceMode::Impulse);
        test.Step();
        CHECK(IsNear(test.Control(box).GetLinearVelocity(), {10.0f, 0.0f, 0.0f}, TOLERANCE));
    }
    SUBCASE("MovePosition")
    {
        box.Add(MakeFree(1.0f, true));
        test.Control(box).MovePosition({1.0f, 0.0f, 0.0f});
        test.Step();
        CHECK(IsNear(test.World(box), {1.0f, 0.0f, 0.0f}, TOLERANCE));
    }
}

TEST_CASE("rigidbody control: commands before the first step keep their order")
{
    ControlScene test;
    const Entity box = test.Add(MakeFree());
    RigidbodyControl control = test.Control(box);
    const Vector3 impulse{10.0f, 0.0f, 0.0f};
    SUBCASE("Sleep のあとの力")
    {
        control.Sleep();
        control.AddForce(impulse, ForceMode::Impulse);
        CHECK_FALSE(control.IsSleeping());
        test.Step();
        CHECK(IsNear(control.GetLinearVelocity(), impulse, TOLERANCE));
    }
    SUBCASE("力のあとの Sleep")
    {
        control.SetLinearVelocity({1.0f, 0.0f, 0.0f});
        control.AddForce(impulse, ForceMode::Impulse);
        control.Sleep();
        CHECK(control.IsSleeping());
        CHECK(control.GetLinearVelocity() == Vector3{});
        test.Step();
        CHECK(control.IsSleeping());
        test.CheckAt(box, {}, {});
    }
    SUBCASE("速度と MovePosition")
    {
        control.SetLinearVelocity(UP);
        control.MovePosition({1.0f, 0.0f, 0.0f});
        test.Step();
        test.CheckAt(box, {1.0f, 0.02f, 0.0f}, UP);
    }
    SUBCASE("速度のあとに Kinematic にする")
    {
        control.SetLinearVelocity({5.0f, 0.0f, 0.0f});
        SetKinematic(box, true);
        test.Step(2);
        test.CheckAt(box, {}, {});
    }
    SUBCASE("行き先のあとに Kinematic をやめる")
    {
        SetKinematic(box, true);
        control.MovePosition({1.0f, 0.0f, 0.0f});
        CHECK_FALSE(control.IsSleeping());
        SetKinematic(box, false);
        test.Step();
        test.CheckAt(box, {}, {});
    }
    SUBCASE("回る速さ")
    {
        control.SetAngularVelocity({0.0f, 2.0f, 0.0f});
        CHECK(control.GetAngularVelocity() == Vector3{0.0f, 2.0f, 0.0f});
        CHECK_FALSE(control.IsSleeping());
        test.Step();
        CHECK(IsNear(control.GetAngularVelocity(), {0.0f, 2.0f, 0.0f}, TOLERANCE));
    }
}

TEST_CASE("rigidbody control: early commands do not depend on the body order")
{
    for (const bool adds_a_first : {true, false})
    {
        CAPTURE(adds_a_first);
        ControlScene test;
        const Vector3 start_b{5.0f, 0.0f, 0.0f};
        const Entity first = test.Add(MakeFree(), adds_a_first ? Vector3{} : start_b);
        const Entity second = test.Add(MakeFree(), adds_a_first ? start_b : Vector3{});
        const Entity a = adds_a_first ? first : second;
        const Entity b = adds_a_first ? second : first;
        test.Control(a).Sleep();
        test.Control(b).MovePosition({1.04f, 0.0f, 0.0f});
        test.Step();
        CHECK(test.Control(a).IsSleeping());
        CHECK_FALSE(test.Control(b).IsSleeping());
        test.CheckAt(a, {}, {});
        test.CheckAt(b, {1.04f, 0.0f, 0.0f}, {});
    }
}

TEST_CASE("rigidbody control: other targets do nothing")
{
    const auto call_everything = [](RigidbodyControl control) {
        CallAll(control, {1.0f, 2.0f, 3.0f}, AxisAngle(UP, 30.0f));
        control.WakeUp();
        control.Sleep();
        CHECK(control.GetLinearVelocity() == Vector3{});
        CHECK(control.GetAngularVelocity() == Vector3{});
        CHECK_FALSE(control.IsSleeping());
    };
    SUBCASE("Kinematic")
    {
        ControlScene test;
        const Entity box = test.AddStepped(MakeFree(1.0f, true));
        RigidbodyControl control = test.Control(box);
        for (const ForceMode mode :
             {ForceMode::Force, ForceMode::Impulse, ForceMode::VelocityChange, ForceMode::Acceleration})
        {
            control.AddForce({1.0f, 0.0f, 0.0f}, mode);
            control.AddTorque({1.0f, 0.0f, 0.0f}, mode);
            control.AddForceAtPosition({1.0f, 0.0f, 0.0f}, UP, mode);
        }
        control.SetLinearVelocity(UP);
        control.SetAngularVelocity(UP);
        test.Step();
        test.CheckAt(box, {}, {});
        SetKinematic(box, false);
        test.Step();
        test.CheckAt(box, {}, {});
        CHECK(control.GetAngularVelocity() == Vector3{});
    }
    SUBCASE("Rigidbody の無い Collider")
    {
        ControlScene test;
        const Entity box = test.Create("Box", {});
        box.Add(BoxCollider{});
        test.Step();
        call_everything(test.Control(box));
        test.Step();
        CHECK(test.World(box) == Vector3{});
    }
    SUBCASE("部品の無いエンティティ")
    {
        ControlScene test;
        const Entity entity = test.Create("Empty", {});
        call_everything(test.Control(entity));
        CHECK(test.GetScene().GetPhysicsScene() == nullptr);
        test.Step();
        CHECK(test.World(entity) == Vector3{});
    }
    SUBCASE("消したエンティティ")
    {
        ControlScene test;
        const Entity box = test.AddStepped(MakeFree());
        test.GetScene().DestroyEntity(box);
        call_everything(test.Control(box));
        test.Step();
    }
    SUBCASE("非アクティブ")
    {
        ControlScene test;
        const Entity parent = test.Create("Parent", {});
        const Entity box = test.CreateChild(parent, "Box", {});
        box.Add(BoxCollider{});
        box.Add(MakeFree());
        test.Step();
        parent.Get<EntityInfo>().is_active = false;
        call_everything(test.Control(box));
        test.Step();
        parent.Get<EntityInfo>().is_active = true;
        test.Step();
        test.CheckAt(box, {}, {});
    }
}

TEST_CASE("rigidbody control: an unusable rigidbody drops its commands at the step")
{
    ControlScene test;
    const Vector3 velocity{3.0f, 0.0f, 0.0f};
    std::optional<Entity> box;
    bool is_kinematic = false;
    SUBCASE("体がまだ無い Dynamic")
    {
        box = test.Add(MakeFree(0.0f));
        test.Control(*box).SetLinearVelocity(velocity);
        CHECK(test.Control(*box).GetLinearVelocity() == velocity);
    }
    SUBCASE("体のある Dynamic")
    {
        box = test.AddStepped(MakeFree());
        test.Control(*box).SetLinearVelocity(velocity);
        box->Get<Rigidbody>().mass = 0.0f;
        test.Control(*box).AddForce({10.0f, 0.0f, 0.0f}, ForceMode::Impulse);
        test.Control(*box).MovePosition({9.0f, 0.0f, 0.0f});
        CHECK(test.Control(*box).GetLinearVelocity() == velocity);
    }
    SUBCASE("体がまだ無い Kinematic")
    {
        is_kinematic = true;
        box = test.Add(MakeFree(0.0f, true));
        test.Control(*box).MovePosition({9.0f, 0.0f, 0.0f});
    }
    CHECK_FALSE(test.Control(*box).IsSleeping());
    test.Step();
    CHECK(test.Control(*box).GetLinearVelocity() == Vector3{});
    CHECK(test.Control(*box).IsSleeping() == is_kinematic);
    box->Get<Rigidbody>().mass = 1.0f;
    test.Step();
    test.CheckAt(*box, {}, {});
}

TEST_CASE("rigidbody control: bad values are refused once")
{
    ControlScene test;
    const Entity box = test.AddStepped(MakeFree());
    const Entity kinematic = test.AddStepped(MakeFree(1.0f, true), {5.0f, 0.0f, 0.0f});
    const PhysicsLogCapture log;
    for (int repeat = 0; repeat < 2; ++repeat)
    {
        for (const float bad : {NOT_A_NUMBER, POSITIVE_INFINITY})
        {
            CallAll(test.Control(box), {0.0f, bad, 0.0f}, {0.0f, bad, 0.0f, 1.0f});
            CallAll(test.Control(kinematic), {0.0f, bad, 0.0f}, {0.0f, bad, 0.0f, 1.0f});
        }
        test.Control(kinematic).SetLinearVelocity(UP);
        test.Control(kinematic).SetAngularVelocity(UP);
    }
    CHECK(log.warnings.size() == 2);
    CHECK(log.Count("無限大") == 1);
    CHECK(log.Count("Kinematic") == 1);
    test.Step();
    test.CheckAt(box, {}, {});
    test.CheckAt(kinematic, {5.0f, 0.0f, 0.0f}, {});
}

TEST_CASE("rigidbody control: huge finite values do not stop the engine")
{
    constexpr float HUGE_VALUE = 3.0e38f;
    const Vector3 huge{HUGE_VALUE, HUGE_VALUE, 0.0f};
    for (const bool has_body : {true, false})
    {
        CAPTURE(has_body);
        ControlScene test;
        const Entity box = test.Add(MakeFree(0.5f));
        if (has_body)
        {
            test.Step();
        }
        for (const ForceMode mode :
             {ForceMode::Force, ForceMode::Impulse, ForceMode::VelocityChange, ForceMode::Acceleration})
        {
            test.Control(box).AddForce(huge, mode);
            test.Control(box).AddForce(huge, mode);
            test.Control(box).AddTorque(huge, mode);
            test.Control(box).AddForceAtPosition(huge, {-1.0f, 1.0f, 1.0f}, mode);
        }
        test.Control(box).SetLinearVelocity(huge);
        test.Control(box).SetAngularVelocity(huge);
        test.Step();
        const Vector3 velocity = test.Control(box).GetLinearVelocity();
        CHECK(std::isfinite(velocity.x));
        CHECK(velocity.x > 1.0e15f);
        CHECK(GetLength(test.Control(box).GetAngularVelocity()) <= 50.1f);
    }
}

TEST_CASE("rigidbody control: a script DLL can add a force")
{
    // DLL の登録は 1 回だけ。読んだあとに、登録済みのシステムから場面を作る。
    REQUIRE(LoadLibraryA("ScriptFixture.dll") != nullptr);
    ControlScene test;
    const Entity box = test.Add(MakeFree());
    box.Get<EntityInfo>().name = "FixtureAddForce";
    test.Step();
    CHECK(test.Control(box).GetLinearVelocity() == Vector3{});
    test.Step();
    CHECK(IsNear(test.Control(box).GetLinearVelocity(), {5.0f, 0.0f, 0.0f}, TOLERANCE));
}

TEST_CASE("rigidbody control: steady forces do not allocate")
{
    ControlScene test;
    std::vector<Entity> boxes;
    for (int index = 0; index < 100; ++index)
    {
        boxes.push_back(test.Add(MakeFree(), {static_cast<float>(index) * 3.0f, 0.0f, 0.0f}));
    }
    const Entity mover = test.Add(MakeFree(1.0f, true), {0.0f, 10.0f, 0.0f});
    float position = 0.0f;
    const auto step = [&] {
        for (const Entity box : boxes)
        {
            test.Control(box).AddForce({0.0f, 0.1f, 0.0f});
            test.Control(box).AddForceAtPosition({0.0f, 0.1f, 0.0f}, {});
        }
        position += 0.01f;
        test.Control(mover).MovePosition({position, 10.0f, 0.0f});
        test.Step();
    };
    for (int index = 0; index < 60; ++index)
    {
        step();
    }
    const uint64_t before = GetThreadAllocationCount();
    for (int index = 0; index < 100; ++index)
    {
        step();
    }
    const uint64_t after = GetThreadAllocationCount();
#ifdef NDEBUG
    // Debug では、標準ライブラリの検査が確保するので、Release だけで数える。
    CHECK(after == before);
#else
    static_cast<void>(before);
    static_cast<void>(after);
#endif
}
