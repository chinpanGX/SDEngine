#include <algorithm>
#include <cmath>
#include <vector>

#include <doctest/doctest.h>

#include "Scene/Physics/PhysicsTestScene.h"

namespace
{
    using SDEngine::Bounds;
    using SDEngine::Quaternion;
    using SDEngine::Vector3;
    using namespace SDEngine::Scene;
    using namespace SDEngine::Tests;
    namespace Physics = SDEngine::Physics;

    constexpr float TOLERANCE = 0.001f;
    const Quaternion QUARTER_TURN_Z{0.0f, 0.0f, 0.70710678f, 0.70710678f};

    // 箱が眠るまで進める。
    void StepUntilSleeping(PhysicsTestScene& test, Entity entity)
    {
        for (int step = 0; step < 200 && !test.GetWorld().IsBodySleeping(test.Body(entity)); ++step)
        {
            test.Step();
        }
        REQUIRE(test.GetWorld().IsBodySleeping(test.Body(entity)));
    }

    Vector3 TransformPoint(const Vector3& point, const DirectX::XMMATRIX& matrix)
    {
        DirectX::XMFLOAT3 stored;
        DirectX::XMStoreFloat3(&stored, DirectX::XMVector3Transform(
                                            DirectX::XMVectorSet(point.x, point.y, point.z, 0.0f), matrix));
        return {stored.x, stored.y, stored.z};
    }
}

TEST_CASE("physics system: a body under a parent falls to the same place")
{
    const Quaternion parent_rotation = [] {
        DirectX::XMFLOAT4 stored;
        DirectX::XMStoreFloat4(&stored, DirectX::XMQuaternionMultiply(
                                            DirectX::XMQuaternionRotationAxis(DirectX::XMVectorSet(0, 1, 0, 0),
                                                                              DirectX::XMConvertToRadians(30.0f)),
                                            DirectX::XMQuaternionRotationAxis(DirectX::XMVectorSet(1, 0, 0, 0),
                                                                              DirectX::XMConvertToRadians(20.0f))));
        return Quaternion{stored.x, stored.y, stored.z, stored.w};
    }();

    // 親の無い箱。同じ世界に置くと当たるので、先に別のシーンで落として、刻みごとの位置を覚える。
    std::vector<Vector3> expected;
    Vector3 expected_size;
    {
        PhysicsTestScene alone;
        const Entity lone = alone.Create("Lone", {0.0f, 5.0f, 0.0f}, parent_rotation);
        lone.Add(BoxCollider{});
        lone.Add(Rigidbody{});
        for (int step = 0; step < 100; ++step)
        {
            alone.Step();
            expected.push_back(alone.World(lone));
        }
        expected_size = GetSize(alone.GetBounds(lone));
    }
    CHECK(expected.back().y < -5.0f);

    PhysicsTestScene test;
    const Entity parent = test.Create("Parent", {3.0f, 2.0f, -1.0f}, parent_rotation, {2.0f, 2.0f, 2.0f});
    const DirectX::XMFLOAT4X4 parent_matrix = test.WorldMatrix(parent);
    const Vector3 local = TransformPoint({0.0f, 5.0f, 0.0f},
                                         DirectX::XMMatrixInverse(nullptr, DirectX::XMLoadFloat4x4(&parent_matrix)));
    const Entity child = test.CreateChild(parent, "Child", local);
    BoxCollider collider;
    collider.size = {0.5f, 0.5f, 0.5f};
    child.Add(collider);
    child.Add(Rigidbody{});
    const Transform parent_before = parent.Read<Transform>();

    float largest = 0.0f;
    for (int step = 0; step < 100; ++step)
    {
        test.Step();
        const Vector3 actual = test.World(child);
        const Vector3& wanted = expected[static_cast<size_t>(step)];
        largest = std::max(largest, GetLength({actual.x - wanted.x, actual.y - wanted.y, actual.z - wanted.z}));
    }
    CHECK(largest <= TOLERANCE);
    CHECK(IsNear(GetSize(test.GetBounds(child)), expected_size, TOLERANCE));
    CHECK(IsSameBits(parent.Read<Transform>(), parent_before));
}

TEST_CASE("physics system: a mirrored parent keeps the pose")
{
    PhysicsTestScene test;
    const Entity parent =
        test.Create("Parent", {0.0f, 0.0f, 0.0f}, AxisAngle({0.0f, 0.0f, 1.0f}, 40.0f), {-1.0f, 1.0f, 1.0f});
    const Entity child = test.CreateChild(parent, "Child", {1.0f, 2.0f, 3.0f});
    child.Add(BoxCollider{});
    Rigidbody rigidbody;
    rigidbody.use_gravity = false;
    child.Add(rigidbody);
    test.Step();
    test.SetVelocity(child, {}, {1.0f, 2.0f, 3.0f});
    for (int step = 0; step < 20; ++step)
    {
        test.Step();
        const DirectX::XMFLOAT4X4 matrix = test.WorldMatrix(child);
        const Physics::BodyPose pose = test.GetWorld().GetBodyPose(test.Body(child));
        DirectX::XMFLOAT3X3 rotation;
        DirectX::XMStoreFloat3x3(&rotation, DirectX::XMMatrixRotationQuaternion(DirectX::XMQuaternionNormalize(
                                                DirectX::XMVectorSet(pose.rotation.x, pose.rotation.y, pose.rotation.z,
                                                                     pose.rotation.w))));
        // 親が X を鏡写しにしているので、行列の X の軸だけが、体の X の軸の逆を向く。
        CHECK(IsNear(Vector3{matrix._11, matrix._12, matrix._13},
                     Vector3{-rotation._11, -rotation._12, -rotation._13}, TOLERANCE));
        CHECK(IsNear(Vector3{matrix._21, matrix._22, matrix._23}, Vector3{rotation._21, rotation._22, rotation._23},
                     TOLERANCE));
        CHECK(IsNear(Vector3{matrix._31, matrix._32, matrix._33}, Vector3{rotation._31, rotation._32, rotation._33},
                     TOLERANCE));
        CHECK(IsNear(test.World(child), pose.position, TOLERANCE));
    }
    // 回っていること（回らなければ、上の比べは何も確かめない）。
    CHECK_FALSE(IsNearRotation(child.Read<Transform>().local_rotation, Quaternion{}, 0.05f));
}

TEST_CASE("physics system: a rotation that is not unit length is normalized")
{
    PhysicsTestScene test;
    Quaternion parent_rotation;
    Quaternion child_rotation;
    Vector3 expected_position;
    Vector3 expected_local;
    SUBCASE("the parent rotation has length 2")
    {
        parent_rotation = {0.0f, 0.0f, 1.4142136f, 1.4142136f};
        expected_position = {0.0f, 0.996076f, 0.0f};
        expected_local = {0.996076f, 0.0f, 0.0f};
    }
    SUBCASE("the parent rotation is all zero")
    {
        parent_rotation = {0.0f, 0.0f, 0.0f, 0.0f};
        child_rotation = QUARTER_TURN_Z;
        expected_position = {1.0f, -0.003924f, 0.0f};
        expected_local = {1.0f, -0.003924f, 0.0f};
    }
    const Entity parent = test.Create("Parent", {0.0f, 0.0f, 0.0f}, parent_rotation);
    const Entity child = test.CreateChild(parent, "Child", {1.0f, 0.0f, 0.0f}, child_rotation);
    BoxCollider collider;
    collider.size = {1.0f, 2.0f, 3.0f};
    child.Add(collider);
    child.Add(Rigidbody{});
    const Transform parent_before = parent.Read<Transform>();

    test.Step();
    const Bounds bounds = test.GetBounds(child);
    const Physics::BodyPose pose = test.GetWorld().GetBodyPose(test.Body(child));
    CHECK(IsNear(GetSize(bounds), {2.0f, 1.0f, 3.0f}, TOLERANCE));
    CHECK(IsNear(GetCenter(bounds), expected_position, TOLERANCE));
    CHECK(IsNear(pose.position, expected_position, TOLERANCE));
    CHECK(IsNearRotation(pose.rotation, QUARTER_TURN_Z, TOLERANCE));
    CHECK(IsNear(child.Read<Transform>().local_position, expected_local, TOLERANCE));
    CHECK(IsNearRotation(child.Read<Transform>().local_rotation, child_rotation, TOLERANCE));
    CHECK(IsSameBits(parent.Read<Transform>(), parent_before));
}

TEST_CASE("physics system: only position and rotation are written")
{
    PhysicsTestScene test;
    const Entity box = test.Create("Box", {0.0f, 5.0f, 0.0f}, {}, {1.0f, 2.0f, 3.0f});
    box.Add(BoxCollider{});
    box.Add(Rigidbody{});
    const Vector3 scale_before = box.Read<Transform>().local_scale;
    test.Step();
    test.SetVelocity(box, {}, {1.0f, 2.0f, 3.0f});
    test.Step(10);
    const Physics::BodyPose pose = test.GetWorld().GetBodyPose(test.Body(box));
    const Transform& transform = box.Read<Transform>();
    CHECK(IsNear(transform.local_position, pose.position, TOLERANCE));
    CHECK(IsNearRotation(transform.local_rotation, pose.rotation, TOLERANCE));
    CHECK(transform.local_position.y < 4.9f);
    CHECK_FALSE(IsNearRotation(transform.local_rotation, Quaternion{}, 0.05f));
    CHECK(IsSameBits(transform.local_scale, scale_before));
}

TEST_CASE("physics system: a written transform moves the body and keeps velocity")
{
    PhysicsTestScene test;
    const Entity box = test.AddBox("Box", {0.0f, 5.0f, 0.0f});
    const Entity parent = test.Create("Parent", {20.0f, 0.0f, 0.0f});
    const Entity child = test.CreateChild(parent, "Child", {0.0f, 5.0f, 0.0f});
    child.Add(BoxCollider{});
    child.Add(Rigidbody{});
    test.Step(5);
    const float box_speed = test.GetVelocity(box).linear.y;
    const float child_speed = test.GetVelocity(child).linear.y;
    const float child_x = test.World(child).x;

    test.Local(box).local_position.x = 10.0f;
    test.Local(parent).local_position.x += 10.0f;
    test.Step();
    CHECK(IsNear(test.World(box).x, 10.0f, TOLERANCE));
    CHECK(IsNear(test.GetWorld().GetBodyPose(test.Body(box)).position.x, 10.0f, TOLERANCE));
    CHECK(IsNear(test.GetVelocity(box).linear.y, box_speed - GRAVITY_STEP_SPEED, TOLERANCE));
    CHECK(IsNear(test.World(child).x, child_x + 10.0f, TOLERANCE));
    CHECK(IsNear(test.GetWorld().GetBodyPose(test.Body(child)).position.x, child_x + 10.0f, TOLERANCE));
    CHECK(IsNear(test.GetVelocity(child).linear.y, child_speed - GRAVITY_STEP_SPEED, TOLERANCE));

    // 次の刻みにも、物理の前の位置へ戻らない。
    test.Step();
    CHECK(IsNear(test.World(box).x, 10.0f, TOLERANCE));
    CHECK(IsNear(test.World(child).x, child_x + 10.0f, TOLERANCE));
}

TEST_CASE("physics system: a moved kinematic body does not carry others")
{
    PhysicsTestScene test;
    const Entity floor = test.AddFloor();
    Rigidbody kinematic;
    kinematic.is_kinematic = true;
    floor.Add(kinematic);
    const Entity box = test.AddBox("Box", {0.0f, 0.5f, 0.0f});
    test.Step(20);
    for (int step = 0; step < 50; ++step)
    {
        test.Local(floor).local_position.x += 0.02f;
        test.Step();
    }
    CHECK(IsNear(test.World(floor).x, 1.0f, TOLERANCE));
    CHECK(IsNear(test.GetWorld().GetBodyPose(test.Body(floor)).position.x, 1.0f, TOLERANCE));
    CHECK(std::abs(test.World(box).x) < 0.01f);
    CHECK(IsNear(test.World(box).y, 0.5f, 0.02f));
}

TEST_CASE("physics system: a simulated parent does not carry a child body")
{
    PhysicsTestScene test;
    const Entity parent = test.AddBox("Parent", {0.0f, 5.0f, 0.0f});
    const Entity child = test.CreateChild(parent, "Child", {3.0f, 0.0f, 0.0f});
    child.Add(BoxCollider{});
    Rigidbody rigidbody;
    rigidbody.use_gravity = false;
    child.Add(rigidbody);
    const Vector3 before = test.World(child);
    test.Step(20);
    CHECK(test.World(parent).y < 4.5f);
    CHECK(IsNear(test.World(child), before, 0.0001f));
    CHECK(child.Read<Transform>().local_position.y > 0.5f);
}

TEST_CASE("physics system: a simulated parent does not carry a fixed child body")
{
    PhysicsTestScene test;
    const Entity parent = test.AddBox("Parent", {0.0f, 5.0f, 0.0f});
    const Entity child = test.CreateChild(parent, "Child", {3.0f, 0.0f, 0.0f});
    child.Add(BoxCollider{});
    Rigidbody rigidbody;
    SUBCASE("the child is kinematic")
    {
        rigidbody.is_kinematic = true;
    }
    SUBCASE("the child is frozen on all six axes")
    {
        rigidbody.freeze_position_x = rigidbody.freeze_position_y = rigidbody.freeze_position_z = true;
        rigidbody.freeze_rotation_x = rigidbody.freeze_rotation_y = rigidbody.freeze_rotation_z = true;
    }
    child.Add(rigidbody);
    test.Step();
    const Physics::BodyPose before = test.GetWorld().GetBodyPose(test.Body(child));
    test.Step(19);
    CHECK(IsNear(test.World(child), {3.0f, 5.0f, 0.0f}, 0.0001f));
    CHECK(IsNear(child.Read<Transform>().local_position.y, 0.82404f, TOLERANCE));
    CHECK(IsSameBits(test.GetWorld().GetBodyPose(test.Body(child)), before));
}

TEST_CASE("physics system: a moved static collider moves its shape")
{
    PhysicsTestScene test;
    const Entity floor = test.AddFloor();
    const Entity box = test.AddBox("Box", {0.0f, 0.5f, 0.0f});
    test.Step();
    StepUntilSleeping(test, box);

    test.Local(floor).local_position.y = -3.5f;
    test.Step();
    CHECK(IsNear(test.GetBounds(floor).max.y, -3.0f, TOLERANCE));
    test.Step(49);
    CHECK(std::abs(test.World(box).y + 2.5f) <= 0.02f);
}

TEST_CASE("physics system: a changed scale rebuilds the shape")
{
    PhysicsTestScene test;
    const Entity floor = test.AddFloor();
    static_cast<void>(floor);
    const Entity box = test.AddBox("Box", {0.0f, 0.5f, 0.0f});
    test.Step(20);
    CHECK(IsNear(GetSize(test.GetBounds(box)).x, 1.0f, 0.05f));

    test.Local(box).local_scale = {2.0f, 2.0f, 2.0f};
    test.Step();
    CHECK(IsNear(GetSize(test.GetBounds(box)).x, 2.0f, 0.05f));
    test.Step(59);
    CHECK(std::abs(test.World(box).y - 1.0f) <= 0.02f);
}
