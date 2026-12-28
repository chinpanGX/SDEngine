#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "Core/FrameTiming.h"
#include "Scene/Physics/PhysicsTestScene.h"
#include "Scene/SceneHolder.h"
#include "Scene/SceneWriter.h"
#include "Scene/WorldSwap.h"

namespace
{
    using SDEngine::Bounds;
    using SDEngine::Guid;
    using SDEngine::Quaternion;
    using SDEngine::Vector3;
    using namespace SDEngine::Scene;
    using namespace SDEngine::Tests;
    namespace Physics = SDEngine::Physics;

    constexpr float TOLERANCE = 0.001f;
    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
    constexpr float POSITIVE_INFINITY = std::numeric_limits<float>::infinity();
    const char* const NOT_FINITE_REASON = "数でない値か無限大";

    // スクリプトの代わりに、FixedUpdate で Transform を書くシステム。target があるあいだだけ書く。
    std::optional<Guid> writer_target;
    float writer_x = 0.0f;

    class PhysicsTestWriterSystem final : public ISystem
    {
      public:
        void Update(SystemContext& context) override
        {
            if (!writer_target.has_value())
            {
                return;
            }
            const auto entity = context.scene.FindEntity(*writer_target);
            if (entity.has_value())
            {
                entity->Get<Transform>().local_position.x = writer_x;
            }
        }
    };

    void StepUntilSleeping(PhysicsTestScene& test, Entity entity)
    {
        for (int step = 0; step < 200 && !test.GetWorld().IsBodySleeping(test.Body(entity)); ++step)
        {
            test.Step();
        }
        REQUIRE(test.GetWorld().IsBodySleeping(test.Body(entity)));
    }

    void SetLayer(Entity entity, int32_t layer)
    {
        entity.Get<EntityInfo>().layer = layer;
    }

    // Transform の回転を、回転ベクトル（軸 × 角度）にする。w が 0 以上の向きで求める。
    Vector3 GetRotationVector(Quaternion rotation)
    {
        if (rotation.w < 0.0f)
        {
            rotation = {-rotation.x, -rotation.y, -rotation.z, -rotation.w};
        }
        const float length = GetLength({rotation.x, rotation.y, rotation.z});
        if (length == 0.0f)
        {
            return {};
        }
        const float angle = 2.0f * std::atan2(length, rotation.w);
        return {rotation.x / length * angle, rotation.y / length * angle, rotation.z / length * angle};
    }

    float GetSpeed(PhysicsTestScene& test, Entity entity)
    {
        return GetLength(test.GetVelocity(entity).linear);
    }
}

SDENGINE_SYSTEM(PhysicsTestWriterSystem, SDEngine::FrameTiming::FixedUpdate)

TEST_CASE("physics system: a box comes to rest on the floor")
{
    PhysicsTestScene test;
    const Entity floor = test.AddFloor();
    static_cast<void>(floor);
    const Entity box = test.AddBox("Box", {0.0f, 5.0f, 0.0f});
    test.Step(50);
    CHECK(test.World(box).y < 4.0f);
    test.Step(49);
    const float before = test.World(box).y;
    test.Step();
    const float after = test.World(box).y;
    CHECK(std::abs(after - 0.5f) <= 0.02f);
    CHECK(std::abs(after - before) / PHYSICS_STEP_SECONDS < 0.01f);
    CHECK(GetSpeed(test, box) < 0.01f);
}

TEST_CASE("physics system: only the frozen axes stop")
{
    for (int frozen = 0; frozen < 6; ++frozen)
    {
        CAPTURE(frozen);
        PhysicsTestScene test;
        const Entity box = test.Create("Box", {0.0f, 0.0f, 0.0f});
        box.Add(BoxCollider{});
        Rigidbody rigidbody;
        rigidbody.use_gravity = false;
        rigidbody.linear_damping = 0.0f;
        rigidbody.angular_damping = 0.0f;
        rigidbody.freeze_position_x = frozen == 0;
        rigidbody.freeze_position_y = frozen == 1;
        rigidbody.freeze_position_z = frozen == 2;
        rigidbody.freeze_rotation_x = frozen == 3;
        rigidbody.freeze_rotation_y = frozen == 4;
        rigidbody.freeze_rotation_z = frozen == 5;
        box.Add(rigidbody);
        test.Step();
        test.SetVelocity(box, {1.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 1.0f});
        test.Step(10);
        const Transform& transform = box.Read<Transform>();
        const Vector3 turned = GetRotationVector(transform.local_rotation);
        const float values[6] = {transform.local_position.x,
                                 transform.local_position.y,
                                 transform.local_position.z,
                                 turned.x,
                                 turned.y,
                                 turned.z};
        for (int axis = 0; axis < 6; ++axis)
        {
            CAPTURE(axis);
            if (axis == frozen)
            {
                CHECK(std::abs(values[axis]) <= 1.0e-4f);
            }
            else
            {
                CHECK(IsNear(values[axis], 0.2f, TOLERANCE));
            }
        }
    }
}

TEST_CASE("physics system: a fully frozen body does not move")
{
    PhysicsTestScene test;
    const Entity frozen = test.Create("Frozen", {0.0f, 2.0f, 0.0f});
    frozen.Add(BoxCollider{});
    Rigidbody rigidbody;
    rigidbody.freeze_position_x = rigidbody.freeze_position_y = rigidbody.freeze_position_z = true;
    rigidbody.freeze_rotation_x = rigidbody.freeze_rotation_y = rigidbody.freeze_rotation_z = true;
    frozen.Add(rigidbody);
    const Entity falling = test.AddBox("Falling", {0.0f, 5.0f, 0.0f});
    const Transform before = frozen.Read<Transform>();
    test.Step(100);
    CHECK(IsSameBits(frozen.Read<Transform>(), before));
    CHECK(std::abs(test.World(falling).y - 3.0f) <= 0.02f);
    CHECK_FALSE(frozen.Read<Rigidbody>().is_kinematic);

    frozen.Get<Rigidbody>().freeze_position_y = false;
    test.Step(50);
    CHECK(test.World(frozen).y < 1.0f);
    CHECK_FALSE(frozen.Read<Rigidbody>().is_kinematic);
}

TEST_CASE("physics system: a rotated body freezes its local axis")
{
    PhysicsTestScene test;
    const Entity box = test.Create("Box", {0.0f, 0.0f, 0.0f}, AxisAngle({0.0f, 0.0f, 1.0f}, 90.0f));
    box.Add(BoxCollider{});
    Rigidbody rigidbody;
    rigidbody.use_gravity = false;
    rigidbody.freeze_rotation_x = true;
    box.Add(rigidbody);
    test.Step();
    test.SetVelocity(box, {}, {1.0f, 1.0f, 1.0f});
    test.Step();
    // Z 軸に 90 度回した体のローカルの X は、ワールドの Y を向く。
    const Vector3 angular = test.GetVelocity(box).angular;
    CHECK(std::abs(angular.y) <= 0.0001f);
    CHECK(angular.x >= 0.9f);
    CHECK(angular.z >= 0.9f);
}

TEST_CASE("physics system: damping reduces the speed")
{
    PhysicsTestScene test;
    const Entity box = test.Create("Box", {0.0f, 0.0f, 0.0f});
    box.Add(BoxCollider{});
    Rigidbody rigidbody;
    rigidbody.use_gravity = false;
    rigidbody.linear_damping = 2.0f;
    box.Add(rigidbody);
    test.Step();
    test.SetVelocity(box, {10.0f, 0.0f, 0.0f});
    const float before = test.World(box).x;
    test.Step();
    CHECK(IsNear(GetSpeed(test, box), 9.6f, TOLERANCE));
    CHECK(IsNear(test.World(box).x - before, 0.192f, TOLERANCE));
}

TEST_CASE("physics system: continuous does not pass a thin wall")
{
    PhysicsTestScene test;
    const Entity wall = test.Create("Wall", {0.0f, 0.0f, 0.0f});
    BoxCollider wall_collider;
    wall_collider.size = {0.1f, 10.0f, 10.0f};
    wall.Add(wall_collider);
    const Entity ball = test.Create("Ball", {-1.0f, 0.0f, 0.0f});
    ball.Add(SphereCollider{});
    Rigidbody rigidbody;
    rigidbody.use_gravity = false;
    SUBCASE("continuous")
    {
        rigidbody.collision_detection = CollisionDetectionMode::Continuous;
        ball.Add(rigidbody);
        test.Step();
        test.SetVelocity(ball, {100.0f, 0.0f, 0.0f});
        test.Step(5);
        CHECK(test.World(ball).x < -0.5f);
    }
    SUBCASE("discrete")
    {
        ball.Add(rigidbody);
        test.Step();
        test.SetVelocity(ball, {100.0f, 0.0f, 0.0f});
        test.Step(5);
        CHECK(test.World(ball).x > 1.0f);
    }
}

TEST_CASE("physics system: disabled layer pairs pass through")
{
    PhysicsTestScene test;
    const Entity floor = test.AddFloor();
    static_cast<void>(floor);
    const Entity box8 = test.AddBox("Box8", {-2.0f, 0.6f, 0.0f});
    SetLayer(box8, 8);
    const Entity box9 = test.AddBox("Box9", {2.0f, 0.6f, 0.0f});
    SetLayer(box9, 9);

    // 片方の向きのビットだけを切る。どちらの向きでも、当たらなくなる。
    bool cuts_floor_row = true;
    SUBCASE("only the bit in the row of the floor layer is cleared")
    {
    }
    SUBCASE("only the bit in the row of the box layer is cleared")
    {
        cuts_floor_row = false;
    }
    const auto cut = [cuts_floor_row](SDEngine::Asset::PhysicsManagerSettings& settings, uint32_t layer) {
        if (cuts_floor_row)
        {
            settings.layer_collision_matrix[0] &= ~(1u << layer);
        }
        else
        {
            settings.layer_collision_matrix[layer] &= ~1u;
        }
    };

    SDEngine::Asset::PhysicsManagerSettings settings;
    cut(settings, 8);
    test.GetRunner().SetPhysicsSettings(settings);
    test.Step(100);
    CHECK(test.World(box8).y < -5.0f);
    CHECK(IsNear(test.World(box9).y, 0.5f, 0.02f));

    // 設定は、再生中に変えても次の刻みで効く。
    settings = SDEngine::Asset::PhysicsManagerSettings{};
    test.GetRunner().SetPhysicsSettings(settings);
    test.Local(box8).local_position = {-2.0f, 0.6f, 0.0f};
    test.SetVelocity(box8, {});
    test.Step(50);
    CHECK(IsNear(test.World(box8).y, 0.5f, 0.02f));
    CHECK(IsNear(test.World(box9).y, 0.5f, 0.02f));

    cut(settings, 9);
    test.GetRunner().SetPhysicsSettings(settings);
    test.Step();
    CHECK(IsNear(test.GetVelocity(box9).linear.y, -GRAVITY_STEP_SPEED, 0.01f));
    test.Step(49);
    CHECK(test.World(box9).y < -4.0f);
    CHECK(IsNear(test.World(box8).y, 0.5f, 0.02f));
}

TEST_CASE("physics system: changes while playing apply on the next step")
{
    PhysicsTestScene test;
    const Entity other = test.AddBox("Other", {10.0f, 5.0f, 0.0f});
    uint32_t expected_count = 2;
    // 関係の無い箱は、どの変更でも体が変わらず、落ち続ける。
    const auto check_other = [&](Physics::BodyId before) {
        CHECK(test.Body(other) == before);
        CHECK(IsNear(test.GetVelocity(other).linear.y, -2.0f * GRAVITY_STEP_SPEED, TOLERANCE));
        CHECK(test.GetWorld().GetBodyCount() == expected_count);
    };

    SUBCASE("a rigidbody is added")
    {
        const Entity target = test.Create("Target", {0.0f, 5.0f, 0.0f});
        target.Add(BoxCollider{});
        test.Step();
        const Physics::BodyId other_body = test.Body(other);
        CHECK(GetSpeed(test, target) == 0.0f);
        target.Add(Rigidbody{});
        test.Step();
        CHECK(IsNear(test.GetVelocity(target).linear.y, -GRAVITY_STEP_SPEED, TOLERANCE));
        check_other(other_body);
    }
    SUBCASE("a rigidbody is removed")
    {
        const Entity target = test.AddBox("Target", {0.0f, 5.0f, 0.0f});
        test.Step();
        const Physics::BodyId other_body = test.Body(other);
        const float before = target.Read<Transform>().local_position.y;
        target.Remove<Rigidbody>();
        test.Step();
        CHECK(IsSameBits(target.Read<Transform>().local_position.y, before));
        check_other(other_body);
    }
    SUBCASE("a collider is added")
    {
        const Entity target = test.AddBox("Target", {0.0f, 5.0f, 0.0f});
        const Entity child = test.CreateChild(target, "Child", {2.0f, 0.0f, 0.0f});
        test.Step();
        const Physics::BodyId other_body = test.Body(other);
        CHECK(IsNear(GetSize(test.GetBounds(target)).x, 1.0f, TOLERANCE));
        child.Add(BoxCollider{});
        test.Step();
        CHECK(IsNear(GetSize(test.GetBounds(target)).x, 3.0f, TOLERANCE));
        check_other(other_body);
    }
    SUBCASE("a collider is removed or disabled")
    {
        const Entity target = test.AddBox("Target", {0.0f, 5.0f, 0.0f});
        const Entity child = test.CreateChild(target, "Child", {2.0f, 0.0f, 0.0f});
        child.Add(BoxCollider{});
        test.Step();
        const Physics::BodyId other_body = test.Body(other);
        CHECK(IsNear(GetSize(test.GetBounds(target)).x, 3.0f, TOLERANCE));
        SUBCASE("removed")
        {
            child.Remove<BoxCollider>();
        }
        SUBCASE("disabled")
        {
            child.Get<BoxCollider>().enabled = false;
        }
        test.Step();
        CHECK(IsNear(GetSize(test.GetBounds(target)).x, 1.0f, TOLERANCE));
        check_other(other_body);
    }
    SUBCASE("the mass changes from 1 to 3")
    {
        Rigidbody floating;
        floating.use_gravity = false;
        const Entity target = test.Create("Target", {0.0f, 5.0f, 0.0f});
        target.Add(SphereCollider{});
        target.Add(floating);
        const Entity partner = test.Create("Partner", {1.0f, 5.0f, 0.0f});
        partner.Add(SphereCollider{});
        partner.Add(floating);
        expected_count = 3;
        test.Step();
        const Physics::BodyId other_body = test.Body(other);
        target.Get<Rigidbody>().mass = 3.0f;
        test.SetVelocity(target, {1.0f, 0.0f, 0.0f});
        test.Step();
        // 跳ね返り 0 の衝突: 3 × 1 / (3 + 1)。
        CHECK(IsNear(test.GetVelocity(target).linear.x, 0.75f, 0.01f));
        CHECK(IsNear(test.GetVelocity(partner).linear.x, 0.75f, 0.01f));
        check_other(other_body);
    }
    SUBCASE("use gravity is turned off")
    {
        const Entity target = test.AddBox("Target", {0.0f, 5.0f, 0.0f});
        test.Step();
        const Physics::BodyId other_body = test.Body(other);
        target.Get<Rigidbody>().use_gravity = false;
        test.Step();
        CHECK(IsNear(test.GetVelocity(target).linear.y, -GRAVITY_STEP_SPEED, TOLERANCE));
        check_other(other_body);
    }
    SUBCASE("is kinematic is turned on")
    {
        const Entity target = test.AddBox("Target", {0.0f, 5.0f, 0.0f});
        test.Step();
        const Physics::BodyId other_body = test.Body(other);
        const Physics::BodyId target_body = test.Body(target);
        const float before = target.Read<Transform>().local_position.y;
        target.Get<Rigidbody>().is_kinematic = true;
        test.Step();
        CHECK(IsSameBits(target.Read<Transform>().local_position.y, before));
        CHECK(GetSpeed(test, target) == 0.0f);
        CHECK(test.Body(target) == target_body);
        check_other(other_body);
    }
    SUBCASE("the size changes")
    {
        const Entity target = test.AddBox("Target", {0.0f, 5.0f, 0.0f});
        test.Step();
        const Physics::BodyId other_body = test.Body(other);
        target.Get<BoxCollider>().size = {2.0f, 1.0f, 1.0f};
        test.Step();
        CHECK(IsNear(GetSize(test.GetBounds(target)), {2.0f, 1.0f, 1.0f}, TOLERANCE));
        check_other(other_body);
    }
    SUBCASE("the layer changes from 0 to 8")
    {
        const Entity floor = test.AddFloor();
        static_cast<void>(floor);
        const Entity target = test.AddBox("Target", {0.0f, 0.5f, 0.0f});
        SDEngine::Asset::PhysicsManagerSettings settings;
        settings.layer_collision_matrix[0] &= ~(1u << 8u);
        settings.layer_collision_matrix[8] &= ~1u;
        test.GetRunner().SetPhysicsSettings(settings);
        expected_count = 3;
        test.Step();
        const Physics::BodyId other_body = test.Body(other);
        CHECK(std::abs(test.GetVelocity(target).linear.y) < 0.01f);
        SetLayer(target, 8);
        test.Step();
        CHECK(IsNear(test.GetVelocity(target).linear.y, -GRAVITY_STEP_SPEED, 0.01f));
        check_other(other_body);
    }
    SUBCASE("the entity is deactivated")
    {
        const Entity target = test.AddBox("Target", {0.0f, 5.0f, 0.0f});
        test.Step();
        const Physics::BodyId other_body = test.Body(other);
        const Transform before = target.Read<Transform>();
        target.Get<EntityInfo>().is_active = false;
        expected_count = 1;
        test.Step();
        CHECK_FALSE(test.FindBody(target).has_value());
        CHECK(IsSameBits(target.Read<Transform>(), before));
        check_other(other_body);
    }
    SUBCASE("the entity is destroyed")
    {
        const Entity target = test.AddBox("Target", {0.0f, 5.0f, 0.0f});
        const Guid guid = target.GetGuid();
        test.Step();
        const Physics::BodyId other_body = test.Body(other);
        // フレームとフレームの間に消す。
        test.GetScene().DestroyEntity(target);
        expected_count = 1;
        test.Step();
        CHECK_FALSE(test.GetScene().GetPhysicsScene()->FindBody(guid).has_value());
        check_other(other_body);
    }
}

TEST_CASE("physics system: switching between static and dynamic adds a new body")
{
    PhysicsTestScene test;
    const Entity box = test.AddBox("Box", {0.0f, 5.0f, 0.0f});
    test.Step(5);
    CHECK(IsNear(test.GetVelocity(box).linear.y, -5.0f * GRAVITY_STEP_SPEED, TOLERANCE));
    const Physics::BodyId dynamic_body = test.Body(box);
    const Transform before = box.Read<Transform>();

    bool removes = false;
    SUBCASE("the rigidbody is removed and added")
    {
        removes = true;
        box.Remove<Rigidbody>();
    }
    SUBCASE("the mass becomes 0 and 1")
    {
        box.Get<Rigidbody>().mass = 0.0f;
    }
    test.Step();
    CHECK(test.GetWorld().GetBodyCount() == 1);
    const Physics::BodyId static_body = test.Body(box);
    CHECK_FALSE(static_body == dynamic_body);
    CHECK(GetSpeed(test, box) == 0.0f);
    CHECK(IsSameBits(box.Read<Transform>(), before));

    if (removes)
    {
        box.Add(Rigidbody{});
    }
    else
    {
        box.Get<Rigidbody>().mass = 1.0f;
    }
    test.Step();
    CHECK(test.GetWorld().GetBodyCount() == 1);
    CHECK_FALSE(test.Body(box) == static_body);
    // 前の速度（-0.981）は覚えていない。
    CHECK(IsNear(test.GetVelocity(box).linear.y, -GRAVITY_STEP_SPEED, TOLERANCE));
}

TEST_CASE("physics system: removing the floor drops a sleeping box")
{
    PhysicsTestScene test;
    const Entity floor = test.AddFloor();
    const Entity box = test.AddBox("Box", {0.0f, 0.5f, 0.0f});
    test.Step();
    StepUntilSleeping(test, box);
    const float before = test.World(box).y;
    SUBCASE("the floor is destroyed")
    {
        test.GetScene().DestroyEntity(floor);
    }
    SUBCASE("the floor is deactivated")
    {
        floor.Get<EntityInfo>().is_active = false;
    }
    SUBCASE("the floor collider is disabled")
    {
        floor.Get<BoxCollider>().enabled = false;
    }
    test.Step(10);
    CHECK(before - test.World(box).y >= 0.05f);
}

TEST_CASE("physics system: an invalid component is reported once")
{
    PhysicsTestScene test;
    PhysicsLogCapture log;
    const auto add_box = [&test](const std::string& name, float x, float size_y) {
        const Entity entity = test.Create(name, {x, 0.0f, 0.0f});
        BoxCollider collider;
        collider.size = {1.0f, size_y, 1.0f};
        entity.Add(collider);
        return entity;
    };
    const Entity size_zero = add_box("SizeZero", 0.0f, 0.0f);
    static_cast<void>(add_box("SizeNegative", 3.0f, -1.0f));
    static_cast<void>(add_box("SizeNaN", 6.0f, NOT_A_NUMBER));
    static_cast<void>(add_box("SizeInfinity", 9.0f, POSITIVE_INFINITY));
    const Entity radius_zero = test.Create("RadiusZero", {12.0f, 0.0f, 0.0f});
    SphereCollider sphere;
    sphere.radius = 0.0f;
    radius_zero.Add(sphere);
    const Entity mass_zero = test.AddBox("MassZero", {15.0f, 5.0f, 0.0f});
    mass_zero.Get<Rigidbody>().mass = 0.0f;
    const Entity mass_nan = test.AddBox("MassNaN", {18.0f, 5.0f, 0.0f});
    mass_nan.Get<Rigidbody>().mass = NOT_A_NUMBER;
    const Entity zero_parent = test.Create("ZeroParent", {21.0f, 5.0f, 0.0f}, {}, {0.0f, 0.0f, 0.0f});
    const Entity zero_child = test.CreateChild(zero_parent, "ZeroChild", {0.0f, 0.0f, 0.0f});
    zero_child.Add(BoxCollider{});
    zero_child.Add(Rigidbody{});
    const Entity good = test.AddBox("Good", {30.0f, 5.0f, 0.0f});

    test.Step(20);
    CHECK(test.World(good).y < 4.5f);
    // 質量の不正な Rigidbody は無いものとして扱うので、箱は動かない体になり、落ちない。
    CHECK(test.World(mass_zero).y == 5.0f);
    CHECK(test.World(mass_nan).y == 5.0f);
    CHECK(log.Count("SizeZero の BoxCollider を使わない", "大きさが 0 以下") == 1);
    CHECK(log.Count("SizeNegative の BoxCollider を使わない", "大きさが 0 以下") == 1);
    CHECK(log.Count("SizeNaN の BoxCollider を使わない", NOT_FINITE_REASON) == 1);
    CHECK(log.Count("SizeInfinity の BoxCollider を使わない", NOT_FINITE_REASON) == 1);
    CHECK(log.Count("RadiusZero の SphereCollider を使わない", "大きさが 0 以下") == 1);
    CHECK(log.Count("MassZero の Rigidbody を使わない", "質量が 0 以下") == 1);
    CHECK(log.Count("MassNaN の Rigidbody を使わない", NOT_FINITE_REASON) == 1);
    CHECK(log.Count("ZeroChild の Rigidbody を使わない", "親の拡大が 0") == 1);
    CHECK(log.Count("ZeroChild の BoxCollider を使わない", "大きさが 0 以下") == 1);
    CHECK(log.warnings.size() == 9);

    // 直してから壊し直すと、もう 1 回出る。
    size_zero.Get<BoxCollider>().size = {1.0f, 1.0f, 1.0f};
    test.Step(2);
    CHECK(test.FindBody(size_zero).has_value());
    CHECK(log.warnings.size() == 9);
    size_zero.Get<BoxCollider>().size = {1.0f, 0.0f, 1.0f};
    test.Step(2);
    CHECK_FALSE(test.FindBody(size_zero).has_value());
    CHECK(log.Count("SizeZero の BoxCollider を使わない", "大きさが 0 以下") == 2);
    CHECK(log.warnings.size() == 10);
}

TEST_CASE("physics system: a non-finite transform is reported once")
{
    PhysicsTestScene test;
    PhysicsLogCapture log;
    const Entity parent = test.Create("Parent", {0.0f, 0.0f, 0.0f});
    const Entity broken = test.CreateChild(parent, "Broken", {0.0f, 5.0f, 0.0f});
    broken.Add(BoxCollider{});
    broken.Add(Rigidbody{});
    const Entity other = test.AddBox("Other", {10.0f, 5.0f, 0.0f});
    const Transform parent_start = parent.Read<Transform>();
    const Transform broken_start = broken.Read<Transform>();
    int steps = 0;

    const auto check_broken = [&] {
        CHECK_FALSE(test.FindBody(broken).has_value());
        CHECK(test.GetWorld().GetBodyCount() == 1);
        CHECK(IsNear(test.GetVelocity(other).linear.y, -static_cast<float>(steps) * GRAVITY_STEP_SPEED, 0.01f));
        CHECK(log.Count("Broken の Rigidbody を使わない", NOT_FINITE_REASON) == 1);
        CHECK(log.Count("Broken の BoxCollider を使わない", NOT_FINITE_REASON) == 1);
        CHECK(log.warnings.size() == 2);
    };

    SUBCASE("broken while playing")
    {
        test.Step(5);
        SUBCASE("the position is not a number")
        {
            test.Local(broken).local_position.y = NOT_A_NUMBER;
        }
        SUBCASE("the position is infinite")
        {
            test.Local(broken).local_position.y = POSITIVE_INFINITY;
        }
        SUBCASE("the rotation is not a number")
        {
            test.Local(broken).local_rotation.x = NOT_A_NUMBER;
        }
        SUBCASE("the position of the parent is not a number")
        {
            test.Local(parent).local_position.x = NOT_A_NUMBER;
        }
        test.Step(10);
        steps = 15;
        check_broken();
    }
    SUBCASE("broken from the start")
    {
        test.Local(broken).local_position.y = NOT_A_NUMBER;
        test.Step(10);
        steps = 10;
        check_broken();
    }

    test.Local(parent) = parent_start;
    test.Local(broken) = broken_start;
    test.Step();
    CHECK(test.GetWorld().GetBodyCount() == 2);
    CHECK(IsNear(test.GetVelocity(broken).linear.y, -GRAVITY_STEP_SPEED, TOLERANCE));
    CHECK(log.warnings.size() == 2);
}

TEST_CASE("physics system: a body over the limit is added when a slot opens")
{
    PhysicsTestScene test;
    PhysicsLogCapture log;
    constexpr int LIMIT = 10240;
    std::optional<Entity> first;
    for (int index = 0; index < LIMIT; ++index)
    {
        const Entity entity = test.Create("Static", {static_cast<float>(index) * 2.0f, 0.0f, 0.0f});
        entity.Add(BoxCollider{});
        if (!first.has_value())
        {
            first = entity;
        }
    }
    const Entity box = test.AddBox("Box", {-10.0f, 5.0f, 0.0f});
    const Transform before = box.Read<Transform>();
    test.Step(3);
    CHECK(test.GetWorld().GetBodyCount() == LIMIT);
    CHECK_FALSE(test.FindBody(box).has_value());
    CHECK(IsSameBits(box.Read<Transform>(), before));
    CHECK(log.errors.size() == 1);

    test.GetScene().DestroyEntity(*first);
    test.Step();
    REQUIRE(test.FindBody(box).has_value());
    CHECK(IsNear(test.GetVelocity(box).linear.y, -GRAVITY_STEP_SPEED, TOLERANCE));
    CHECK(test.GetWorld().GetBodyCount() == LIMIT);
}

TEST_CASE("physics system: a trigger collider does not collide")
{
    PhysicsTestScene test;
    const Entity floor = test.AddFloor();
    floor.Get<BoxCollider>().is_trigger = true;
    const Entity box = test.AddBox("Box", {0.0f, 0.5f, 0.0f});
    test.Step(50);
    CHECK(test.World(box).y < -1.0f);
    CHECK_FALSE(test.FindBody(floor).has_value());
}

TEST_CASE("physics system: stopping restores the transforms")
{
    // エディタのデータ（YAML）を作る。
    std::string document;
    Guid guid;
    {
        PhysicsTestScene source;
        const Entity box = source.AddBox("Box", {0.0f, 5.0f, 0.0f});
        box.Get<Transform>().local_rotation = AxisAngle({0.0f, 0.0f, 1.0f}, 30.0f);
        guid = box.GetGuid();
        const auto written = WriteSceneYaml(source.GetScene());
        REQUIRE(written.has_value());
        document = *written;
    }
    const auto schedule = BuildSchedule(SystemRegistry::Get().GetSystems());
    REQUIRE(schedule.has_value());
    SystemRunner runner(*schedule);
    SDEngine::TaskScheduler scheduler;
    PlayController controller;
    SceneHolder holder(std::make_unique<Scene>());
    const auto swap = [&] {
        auto scene = RebuildFromSceneYaml(document);
        REQUIRE(scene.has_value());
        holder.Replace(std::move(*scene));
    };
    const auto run = [&](int count) {
        for (int index = 0; index < count; ++index)
        {
            scheduler.BeginFrame();
            runner.Run(holder.Get(), controller.BeginFrame(), PHYSICS_STEP_SECONDS);
        }
    };
    const auto find_box = [&] {
        const auto entity = holder.Get().FindEntity(guid);
        REQUIRE(entity.has_value());
        return *entity;
    };

    swap();
    const Transform saved = find_box().Read<Transform>();
    controller.SetState(PlayState::Playing);
    run(1);
    const float first_y = find_box().Read<Transform>().local_position.y;
    CHECK(first_y < 5.0f);
    run(49);
    CHECK(find_box().Read<Transform>().local_position.y < 4.0f);
    CHECK(holder.Get().GetPhysicsScene() != nullptr);

    // 停止の全体送り。
    controller.SetState(PlayState::Stopped);
    swap();
    run(1);
    CHECK(IsSameBits(find_box().Read<Transform>().local_position, saved.local_position));
    CHECK(IsSameBits(find_box().Read<Transform>().local_rotation, saved.local_rotation));
    CHECK(holder.Get().GetPhysicsScene() == nullptr);

    // 前の再生の速度は残らない。
    controller.SetState(PlayState::Playing);
    run(1);
    CHECK(find_box().Read<Transform>().local_position.y == first_y);
}

TEST_CASE("physics system: no world without physics components")
{
    PhysicsTestScene test;
    const Entity entity = test.Create("Empty", {0.0f, 0.0f, 0.0f});
    test.Step(10);
    CHECK(test.GetScene().GetPhysicsScene() == nullptr);
    entity.Add(BoxCollider{});
    test.Step();
    REQUIRE(test.GetScene().GetPhysicsScene() != nullptr);
    CHECK(test.GetWorld().GetBodyCount() == 1);
}

TEST_CASE("physics system: runs after the scripts")
{
    PhysicsTestScene test;
    const Entity box = test.Create("Box", {0.0f, 0.0f, 0.0f});
    box.Add(BoxCollider{});
    Rigidbody rigidbody;
    rigidbody.use_gravity = false;
    box.Add(rigidbody);
    test.Step();

    writer_target = box.GetGuid();
    writer_x = 7.0f;
    test.Step();
    writer_target.reset();
    // FixedUpdate のシステムが書いた値が、同じ刻みの世界の姿勢に入る。
    CHECK(IsNear(test.GetWorld().GetBodyPose(test.Body(box)).position.x, 7.0f, TOLERANCE));

    const auto order = test.GetRunner().GetExecutionOrder();
    const auto& fixed = order[static_cast<size_t>(SDEngine::FrameTiming::FixedUpdate)];
    REQUIRE_FALSE(fixed.empty());
    CHECK(fixed.back() == "PhysicsSystem");
    CHECK(std::ranges::find(fixed, "PhysicsTestWriterSystem") != fixed.end());
}

TEST_CASE("physics system: steady steps do not allocate")
{
    PhysicsTestScene test;
    const Entity floor = test.AddFloor();
    Rigidbody kinematic;
    kinematic.is_kinematic = true;
    floor.Add(kinematic);
    std::vector<Entity> boxes;
    for (int row = 0; row < 10; ++row)
    {
        for (int column = 0; column < 10; ++column)
        {
            boxes.push_back(test.AddBox(
                "Box", {static_cast<float>(column) * 1.5f - 6.75f, 0.5f + static_cast<float>(row) * 1.01f, 0.0f}));
        }
    }
    const Entity parent = test.Create("Parent", {0.0f, 0.0f, 5.0f}, AxisAngle({0.0f, 1.0f, 0.0f}, 30.0f));
    const Entity child = test.CreateChild(parent, "Child", {0.0f, 0.5f, 0.0f});
    child.Add(BoxCollider{});
    child.Add(Rigidbody{});
    boxes.push_back(child);
    test.Step(60);

    std::vector<Physics::BodyId> bodies;
    for (const Entity box : boxes)
    {
        bodies.push_back(test.Body(box));
    }
    Physics::PhysicsWorld& world = test.GetWorld();
    // 眠らないように、毎刻み小さな速度を与える。1 回目は、数える前に回す。
    const auto step = [&] {
        for (const Physics::BodyId body : bodies)
        {
            world.SetBodyVelocity(body, Physics::BodyVelocity{{0.0f, 0.05f, 0.0f}, {}});
        }
        test.Step();
    };
    step();
    const uint64_t before = GetThreadAllocationCount();
    for (int index = 0; index < 100; ++index)
    {
        step();
    }
    const uint64_t after = GetThreadAllocationCount();
    uint32_t sleeping = 0;
    for (const Physics::BodyId body : bodies)
    {
        sleeping += world.IsBodySleeping(body) ? 1u : 0u;
    }
    CHECK(sleeping == 0);
#ifdef NDEBUG
    // Debug では、標準ライブラリの検査が確保するので、Release だけで数える。
    CHECK(after == before);
#else
    static_cast<void>(before);
    static_cast<void>(after);
#endif
}

TEST_CASE("physics system: values survive saving and loading")
{
    // 既定の値は、Unity の実測と同じ。
    const Rigidbody default_rigidbody;
    CHECK(default_rigidbody.mass == 1.0f);
    CHECK(default_rigidbody.linear_damping == 0.0f);
    CHECK(default_rigidbody.angular_damping == 0.05f);
    CHECK(default_rigidbody.use_gravity);
    CHECK_FALSE(default_rigidbody.is_kinematic);
    CHECK(default_rigidbody.interpolate == RigidbodyInterpolation::None);
    CHECK(default_rigidbody.collision_detection == CollisionDetectionMode::Discrete);
    CHECK_FALSE((default_rigidbody.freeze_position_x || default_rigidbody.freeze_position_y ||
                 default_rigidbody.freeze_position_z || default_rigidbody.freeze_rotation_x ||
                 default_rigidbody.freeze_rotation_y || default_rigidbody.freeze_rotation_z));
    const BoxCollider default_box;
    CHECK((default_box.enabled && !default_box.is_trigger));
    CHECK(default_box.material == SDEngine::AssetRef{});
    CHECK(default_box.center == Vector3{});
    CHECK(default_box.size == Vector3{1.0f, 1.0f, 1.0f});
    const SphereCollider default_sphere;
    CHECK((default_sphere.enabled && !default_sphere.is_trigger));
    CHECK(default_sphere.radius == 0.5f);
    const CapsuleCollider default_capsule;
    CHECK((default_capsule.enabled && !default_capsule.is_trigger));
    CHECK(default_capsule.radius == 0.5f);
    CHECK(default_capsule.height == 1.0f);
    CHECK(default_capsule.direction == CapsuleDirection::YAxis);

    const auto material_guid = Guid::Parse("0123456789abcdef0123456789abcdef");
    REQUIRE(material_guid.has_value());
    const SDEngine::AssetRef material{*material_guid, 13400000};

    PhysicsTestScene source;
    const Entity entity = source.Create("All", {0.0f, 0.0f, 0.0f});
    const Guid guid = entity.GetGuid();
    Rigidbody rigidbody;
    rigidbody.mass = 2.5f;
    rigidbody.linear_damping = 0.25f;
    rigidbody.angular_damping = 0.75f;
    rigidbody.use_gravity = false;
    rigidbody.is_kinematic = true;
    rigidbody.interpolate = RigidbodyInterpolation::Extrapolate;
    rigidbody.collision_detection = CollisionDetectionMode::Continuous;
    rigidbody.freeze_position_x = true;
    rigidbody.freeze_position_z = true;
    rigidbody.freeze_rotation_y = true;
    entity.Add(rigidbody);
    BoxCollider box;
    box.enabled = false;
    box.is_trigger = true;
    box.material = material;
    box.center = {1.0f, 2.0f, 3.0f};
    box.size = {4.0f, 5.0f, 6.0f};
    entity.Add(box);
    SphereCollider sphere;
    sphere.enabled = false;
    sphere.is_trigger = true;
    sphere.material = material;
    sphere.center = {-1.0f, -2.0f, -3.0f};
    sphere.radius = 1.25f;
    entity.Add(sphere);
    CapsuleCollider capsule;
    capsule.enabled = false;
    capsule.is_trigger = true;
    capsule.material = material;
    capsule.center = {7.0f, 8.0f, 9.0f};
    capsule.radius = 0.75f;
    capsule.height = 3.5f;
    capsule.direction = CapsuleDirection::ZAxis;
    entity.Add(capsule);

    const auto written = WriteSceneYaml(source.GetScene());
    REQUIRE(written.has_value());
    for (const char* key : {"Rigidbody:", "BoxCollider:", "SphereCollider:", "CapsuleCollider:", "m_Material:",
                            "m_Mass:", "m_FreezePositionX:"})
    {
        CAPTURE(key);
        CHECK(written->find(key) != std::string::npos);
    }
    const auto loaded = RebuildFromSceneYaml(*written);
    REQUIRE(loaded.has_value());
    const auto found = (*loaded)->FindEntity(guid);
    REQUIRE(found.has_value());

    const Rigidbody& read_rigidbody = found->Read<Rigidbody>();
    CHECK(read_rigidbody.mass == rigidbody.mass);
    CHECK(read_rigidbody.linear_damping == rigidbody.linear_damping);
    CHECK(read_rigidbody.angular_damping == rigidbody.angular_damping);
    CHECK(read_rigidbody.use_gravity == rigidbody.use_gravity);
    CHECK(read_rigidbody.is_kinematic == rigidbody.is_kinematic);
    CHECK(read_rigidbody.interpolate == rigidbody.interpolate);
    CHECK(read_rigidbody.collision_detection == rigidbody.collision_detection);
    CHECK(read_rigidbody.freeze_position_x);
    CHECK_FALSE(read_rigidbody.freeze_position_y);
    CHECK(read_rigidbody.freeze_position_z);
    CHECK_FALSE(read_rigidbody.freeze_rotation_x);
    CHECK(read_rigidbody.freeze_rotation_y);
    CHECK_FALSE(read_rigidbody.freeze_rotation_z);

    const BoxCollider& read_box = found->Read<BoxCollider>();
    CHECK((!read_box.enabled && read_box.is_trigger));
    CHECK(read_box.material == material);
    CHECK(read_box.center == box.center);
    CHECK(read_box.size == box.size);

    const SphereCollider& read_sphere = found->Read<SphereCollider>();
    CHECK((!read_sphere.enabled && read_sphere.is_trigger));
    CHECK(read_sphere.material == material);
    CHECK(read_sphere.center == sphere.center);
    CHECK(read_sphere.radius == sphere.radius);

    const CapsuleCollider& read_capsule = found->Read<CapsuleCollider>();
    CHECK((!read_capsule.enabled && read_capsule.is_trigger));
    CHECK(read_capsule.material == material);
    CHECK(read_capsule.center == capsule.center);
    CHECK(read_capsule.radius == capsule.radius);
    CHECK(read_capsule.height == capsule.height);
    CHECK(read_capsule.direction == capsule.direction);
}

TEST_CASE("physics system: looking for physics parts in a scene without them does not allocate")
{
    Scene scene;

    // 物理の部品を一度も持たなかったシーンで、初めて調べるときを測る。
    const uint64_t before = GetThreadAllocationCount();
    const bool has_any = scene.HasAny<Rigidbody>() || scene.HasAny<BoxCollider>() || scene.HasAny<SphereCollider>() ||
                         scene.HasAny<CapsuleCollider>();
    const uint64_t after = GetThreadAllocationCount();

    CHECK_FALSE(has_any);
    CHECK(after - before == 0);
}
