#include <algorithm>
#include <cmath>
#include <limits>

#include <doctest/doctest.h>

#include "Scene/Physics/ColliderShape.h"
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

    // 形の外接の箱の長さ。回転した軸の絶対値に、半分の長さを掛けて足す。
    Vector3 GetShapeSize(const Physics::ShapeDesc& shape)
    {
        DirectX::XMFLOAT3X3 rotation;
        DirectX::XMStoreFloat3x3(
            &rotation, DirectX::XMMatrixRotationQuaternion(DirectX::XMVectorSet(shape.rotation.x, shape.rotation.y,
                                                                                shape.rotation.z, shape.rotation.w)));
        Vector3 half{shape.radius, shape.radius, shape.radius};
        Vector3 extents{0.0f, shape.half_height, 0.0f};
        if (shape.type == Physics::ShapeType::Box)
        {
            half = {0.0f, 0.0f, 0.0f};
            extents = shape.half_extents;
        }
        else if (shape.type == Physics::ShapeType::Sphere)
        {
            extents = {0.0f, 0.0f, 0.0f};
        }
        const float lengths[3] = {extents.x, extents.y, extents.z};
        float size[3] = {half.x, half.y, half.z};
        for (int row = 0; row < 3; ++row)
        {
            for (int column = 0; column < 3; ++column)
            {
                size[column] += std::abs(rotation.m[row][column]) * lengths[row];
            }
        }
        return {size[0] * 2.0f, size[1] * 2.0f, size[2] * 2.0f};
    }

    struct ShapeCase
    {
        const char* name;
        Vector3 scale;
        Vector3 size;
        Vector3 center;
    };

    // collider を持つ動かないエンティティを scale で置き、MakeShapeDesc と、世界に入れた体の両方を見る。
    template <typename Collider> void CheckShape(const ShapeCase& expected, const Collider& collider)
    {
        CAPTURE(expected.name);
        const auto shape = MakeShapeDesc(collider, ComposeLocalMatrix(expected.scale, Quaternion{}, Vector3{}));
        REQUIRE(shape.has_value());
        CHECK(IsNear(GetShapeSize(*shape), expected.size, TOLERANCE));
        CHECK(IsNear(shape->position, expected.center, TOLERANCE));

        PhysicsTestScene test;
        const Entity entity = test.Create("Shape", {0.0f, 0.0f, 0.0f}, {}, expected.scale);
        entity.Add(collider);
        test.Step();
        const Bounds bounds = test.GetBounds(entity);
        CHECK(IsNear(GetSize(bounds), expected.size, TOLERANCE));
        CHECK(IsNear(GetCenter(bounds), expected.center, TOLERANCE));
    }

    CapsuleCollider MakeCapsule(CapsuleDirection direction, float height)
    {
        CapsuleCollider collider;
        collider.direction = direction;
        collider.height = height;
        return collider;
    }
}

TEST_CASE("physics system: shapes use the scale of each axis")
{
    BoxCollider offset_box;
    offset_box.center = {1.0f, 1.0f, 1.0f};
    CheckShape({"box", {1.0f, 2.0f, 3.0f}, {1.0f, 2.0f, 3.0f}, {}}, BoxCollider{});
    CheckShape({"sphere", {1.0f, 2.0f, 3.0f}, {3.0f, 3.0f, 3.0f}, {}}, SphereCollider{});
    CheckShape({"capsule z", {1.0f, 2.0f, 3.0f}, {2.0f, 2.0f, 3.0f}, {}}, MakeCapsule(CapsuleDirection::ZAxis, 1.0f));
    CheckShape({"capsule height 0.2", {1.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, {}},
               MakeCapsule(CapsuleDirection::YAxis, 0.2f));
    CheckShape({"capsule height 0", {1.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, {}},
               MakeCapsule(CapsuleDirection::YAxis, 0.0f));
    CheckShape({"capsule height -1", {1.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, {}},
               MakeCapsule(CapsuleDirection::YAxis, -1.0f));
    CheckShape({"box center", {-1.0f, 2.0f, -3.0f}, {1.0f, 2.0f, 3.0f}, {-1.0f, 2.0f, -3.0f}}, offset_box);
    CheckShape({"sphere mirrored", {-1.0f, -2.0f, -3.0f}, {3.0f, 3.0f, 3.0f}, {}}, SphereCollider{});
    CheckShape({"capsule x", {1.0f, 2.0f, 3.0f}, {4.0f, 3.0f, 3.0f}, {}}, MakeCapsule(CapsuleDirection::XAxis, 4.0f));
    CheckShape({"capsule y", {1.0f, 2.0f, 3.0f}, {3.0f, 8.0f, 3.0f}, {}}, MakeCapsule(CapsuleDirection::YAxis, 4.0f));
}

TEST_CASE("collider shape: sizes that are not positive or not finite are refused")
{
    const DirectX::XMFLOAT4X4 identity = ComposeLocalMatrix({1.0f, 1.0f, 1.0f}, Quaternion{}, Vector3{});
    const float not_a_number = std::numeric_limits<float>::quiet_NaN();
    const float infinity = std::numeric_limits<float>::infinity();
    BoxCollider box;
    for (const float value : {0.0f, -1.0f})
    {
        box.size = {1.0f, value, 1.0f};
        const auto shape = MakeShapeDesc(box, identity);
        REQUIRE_FALSE(shape.has_value());
        CHECK(shape.error() == ColliderProblem::NotPositive);
    }
    for (const float value : {not_a_number, infinity})
    {
        box.size = {1.0f, value, 1.0f};
        const auto shape = MakeShapeDesc(box, identity);
        REQUIRE_FALSE(shape.has_value());
        CHECK(shape.error() == ColliderProblem::NotFinite);
    }
    SphereCollider sphere;
    sphere.radius = 0.0f;
    CHECK(MakeShapeDesc(sphere, identity).error() == ColliderProblem::NotPositive);
    CapsuleCollider capsule;
    capsule.radius = 0.0f;
    CHECK(MakeShapeDesc(capsule, identity).error() == ColliderProblem::NotPositive);
    // 拡大 0 の行列でも、0 以下の大きさとして断る。
    CHECK(MakeShapeDesc(BoxCollider{}, ComposeLocalMatrix({0.0f, 1.0f, 1.0f}, Quaternion{}, Vector3{})).error() ==
          ColliderProblem::NotPositive);
    DirectX::XMFLOAT4X4 broken = identity;
    broken._42 = not_a_number;
    CHECK(MakeShapeDesc(SphereCollider{}, broken).error() == ColliderProblem::NotFinite);
}

TEST_CASE("physics system: shear uses only the axis lengths")
{
    // 親の拡大 (2,1,1) の下で、子を Z 軸に 45 度回すと、行列は斜めにゆがむ。
    const DirectX::XMFLOAT4X4 matrix =
        MultiplyMatrices(ComposeLocalMatrix({1.0f, 1.0f, 1.0f}, AxisAngle({0.0f, 0.0f, 1.0f}, 45.0f), Vector3{}),
                         ComposeLocalMatrix({2.0f, 1.0f, 1.0f}, Quaternion{}, Vector3{}));
    const auto shape = MakeShapeDesc(BoxCollider{}, matrix);
    REQUIRE(shape.has_value());
    const float expected = std::sqrt(2.5f);
    CHECK(IsNear(shape->half_extents.x * 2.0f, expected, TOLERANCE));
    CHECK(IsNear(shape->half_extents.y * 2.0f, expected, TOLERANCE));
    CHECK(IsNear(shape->half_extents.z * 2.0f, 1.0f, TOLERANCE));
    // 回転は長さ 1 のクォータニオンなので、3 本の軸は直交する。X の軸は、行列の X の行と同じ向き。
    const Quaternion& q = shape->rotation;
    CHECK(IsNear(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w, 1.0f, 1.0e-5f));
    DirectX::XMFLOAT3X3 rotation;
    DirectX::XMStoreFloat3x3(&rotation, DirectX::XMMatrixRotationQuaternion(DirectX::XMVectorSet(q.x, q.y, q.z, q.w)));
    CHECK(IsNear(Vector3{rotation._11, rotation._12, rotation._13},
                 Vector3{matrix._11 / expected, matrix._12 / expected, matrix._13 / expected}, TOLERANCE));

    PhysicsTestScene test;
    const Entity parent = test.Create("Parent", {0.0f, 0.0f, 0.0f}, {}, {2.0f, 1.0f, 1.0f});
    const Entity child = test.CreateChild(parent, "Child", {0.0f, 0.0f, 0.0f}, AxisAngle({0.0f, 0.0f, 1.0f}, 45.0f));
    child.Add(BoxCollider{});
    test.Step();
    // 長さ √2.5 の箱を、ゆがみを無視した向き（X の行の向き）に回した外接の箱。
    const Vector3 size = GetSize(test.GetBounds(child));
    const float cosine = std::abs(matrix._11) / expected;
    const float sine = std::abs(matrix._12) / expected;
    CHECK(IsNear(size.x, expected * (cosine + sine), TOLERANCE));
    CHECK(IsNear(size.y, expected * (cosine + sine), TOLERANCE));
    CHECK(IsNear(size.z, 1.0f, TOLERANCE));
}

TEST_CASE("physics system: a rotated child collider uses the scale of its body")
{
    PhysicsTestScene test;
    Quaternion body_rotation;
    Vector3 expected_size{2.8284f, 3.5355f, 1.0f};
    Vector3 expected_center{2.0f, 0.0f, 0.0f};
    SUBCASE("the body is not rotated")
    {
    }
    SUBCASE("the body is rotated 90 degrees around z")
    {
        body_rotation = AxisAngle({0.0f, 0.0f, 1.0f}, 90.0f);
        expected_size = {3.5355f, 2.8284f, 1.0f};
        expected_center = {0.0f, 2.0f, 0.0f};
    }
    const Entity body = test.Create("Body", {0.0f, 0.0f, 0.0f}, body_rotation, {2.0f, 1.0f, 1.0f});
    Rigidbody rigidbody;
    rigidbody.use_gravity = false;
    body.Add(rigidbody);
    const Entity child = test.CreateChild(body, "Child", {1.0f, 0.0f, 0.0f}, AxisAngle({0.0f, 0.0f, 1.0f}, 45.0f));
    BoxCollider collider;
    collider.size = {1.0f, 2.0f, 1.0f};
    child.Add(collider);
    test.Step();
    const Bounds bounds = test.GetBounds(body);
    CHECK(IsNear(GetSize(bounds), expected_size, TOLERANCE));
    CHECK(IsNear(GetCenter(bounds), expected_center, TOLERANCE));
}

TEST_CASE("physics system: child colliders join the nearest rigidbody")
{
    PhysicsTestScene test;
    const Entity body = test.Create("Body", {0.0f, 5.0f, 0.0f});
    body.Add(Rigidbody{});
    const Entity left = test.CreateChild(body, "Left", {-1.0f, 0.0f, 0.0f});
    left.Add(BoxCollider{});
    const Entity right = test.CreateChild(body, "Right", {1.0f, 0.0f, 0.0f});
    right.Add(BoxCollider{});
    const Transform left_before = left.Read<Transform>();
    const Transform right_before = right.Read<Transform>();

    test.Step();
    CHECK(test.GetWorld().GetBodyCount() == 1);
    const Bounds bounds = test.GetBounds(body);
    CHECK(IsNear(GetSize(bounds), {3.0f, 1.0f, 1.0f}, TOLERANCE));
    CHECK(IsNear(GetCenter(bounds), {0.0f, 4.996076f, 0.0f}, TOLERANCE));
    CHECK_FALSE(test.FindBody(left).has_value());
    CHECK_FALSE(test.FindBody(right).has_value());

    test.Step(19);
    CHECK(IsNear(test.World(body).y, 4.17596f, TOLERANCE));
    CHECK(IsNear(test.World(left).y, 4.17596f, TOLERANCE));
    CHECK(IsNear(test.World(right).y, 4.17596f, TOLERANCE));
    CHECK(IsSameBits(left.Read<Transform>(), left_before));
    CHECK(IsSameBits(right.Read<Transform>(), right_before));
}

TEST_CASE("physics system: a rigidbody in between owns its colliders")
{
    PhysicsTestScene test;
    PhysicsLogCapture log;
    const Entity a = test.AddBox("A", {0.0f, 5.0f, 0.0f});
    const Entity b = test.CreateChild(a, "B", {3.0f, 0.0f, 0.0f});
    Rigidbody rigidbody;
    rigidbody.use_gravity = false;
    const Entity c = test.CreateChild(b, "C", {1.0f, 0.0f, 0.0f});
    c.Add(BoxCollider{});

    SUBCASE("the rigidbody in between is usable")
    {
        b.Add(rigidbody);
        test.Step();
        CHECK(test.GetWorld().GetBodyCount() == 2);
        CHECK(IsNear(GetSize(test.GetBounds(a)), {1.0f, 1.0f, 1.0f}, TOLERANCE));
        CHECK(IsNear(GetCenter(test.GetBounds(a)), {0.0f, 4.996076f, 0.0f}, TOLERANCE));
        CHECK(IsNear(GetSize(test.GetBounds(b)), {1.0f, 1.0f, 1.0f}, TOLERANCE));
        CHECK(IsNear(GetCenter(test.GetBounds(b)), {4.0f, 5.0f, 0.0f}, TOLERANCE));
        CHECK(log.warnings.empty());
    }
    SUBCASE("the rigidbody in between has no mass")
    {
        rigidbody.mass = 0.0f;
        b.Add(rigidbody);
        test.Step();
        CHECK(test.GetWorld().GetBodyCount() == 1);
        CHECK(IsNear(GetSize(test.GetBounds(a)), {5.0f, 1.0f, 1.0f}, TOLERANCE));
        CHECK(IsNear(GetCenter(test.GetBounds(a)), {2.0f, 4.996076f, 0.0f}, TOLERANCE));
        CHECK_FALSE(test.FindBody(b).has_value());
        CHECK(log.warnings.size() == 1);
        CHECK(log.Count("B", "Rigidbody") == 1);
        CHECK(log.Count("質量が 0 以下") == 1);
    }
}
