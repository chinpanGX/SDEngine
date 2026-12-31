#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

#include <DirectXMath.h>
#include <doctest/doctest.h>

#include "Asset/BuiltinAssets.h"
#include "Asset/ModelData.h"
#include "Core/Math.h"
#include "Physics/MeshShape.h"
#include "Physics/PhysicsBody.h"
#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsWorld.h"
#include "RenderPipeline/EditorOverlay/ColliderGizmoRenderer.h"
#include "Runtime/ColliderGizmoExtract.h"
#include "Scene/Physics/BoxCollider.h"
#include "Scene/Physics/CapsuleCollider.h"
#include "Scene/Physics/ColliderShape.h"
#include "Scene/Physics/SphereCollider.h"

// Collider の線の形。描く点の外接の箱を、物理の形の外接の箱と比べる。
namespace
{
    using namespace SDEngine;

    constexpr float TOLERANCE = 0.001f;
    constexpr Vector3 NO_ROTATION = {0.0f, 0.0f, 0.0f};
    constexpr Vector3 TILTED = {20.0f, 30.0f, 40.0f};

    // 拡大のあとに、度の回転（X、Y、Z）を掛けた行列。位置は原点。
    DirectX::XMFLOAT4X4 MakeMatrix(const Vector3& scale, const Vector3& degrees)
    {
        const DirectX::XMMATRIX matrix = DirectX::XMMatrixScaling(scale.x, scale.y, scale.z) *
                                         DirectX::XMMatrixRotationRollPitchYaw(DirectX::XMConvertToRadians(degrees.x),
                                                                               DirectX::XMConvertToRadians(degrees.y),
                                                                               DirectX::XMConvertToRadians(degrees.z));
        DirectX::XMFLOAT4X4 stored;
        DirectX::XMStoreFloat4x4(&stored, matrix);
        return stored;
    }

    std::vector<Float3> MakeLines(const Physics::ShapeDesc& shape)
    {
        std::vector<Float3> points;
        RenderPipeline::AppendColliderLines(ToColliderGizmoInput(shape), points);
        return points;
    }

    Bounds GetBounds(const std::vector<Float3>& points)
    {
        Bounds bounds;
        for (const Float3& point : points)
        {
            bounds.Expand(point);
        }
        return bounds;
    }

    // shape の position を中心に、shape の回転の逆で点を戻す。
    std::vector<Float3> Unrotate(const std::vector<Float3>& points, const Physics::ShapeDesc& shape)
    {
        const DirectX::XMVECTOR rotation = DirectX::XMQuaternionNormalize(
            DirectX::XMVectorSet(shape.rotation.x, shape.rotation.y, shape.rotation.z, shape.rotation.w));
        const DirectX::XMVECTOR center = DirectX::XMVectorSet(shape.position.x, shape.position.y, shape.position.z, 0);
        std::vector<Float3> result;
        for (const Float3& point : points)
        {
            const DirectX::XMVECTOR local = DirectX::XMVector3InverseRotate(
                DirectX::XMVectorSubtract(DirectX::XMVectorSet(point.x, point.y, point.z, 0), center), rotation);
            DirectX::XMFLOAT3 stored;
            DirectX::XMStoreFloat3(&stored, DirectX::XMVectorAdd(local, center));
            result.push_back({stored.x, stored.y, stored.z});
        }
        return result;
    }

    // shape だけを持つ動かない体の、外接の箱。
    Bounds GetPhysicsBounds(const Physics::ShapeDesc& shape)
    {
        Physics::PhysicsWorld world{Physics::PhysicsWorldDesc{}};
        const auto body = world.AddBody(Physics::BodyDesc{}, std::span<const Physics::ShapeDesc>(&shape, 1));
        REQUIRE(body.has_value());
        return world.GetBodyBounds(*body);
    }

    void CheckSameBounds(const Bounds& lines, const Bounds& physics)
    {
        CHECK(std::abs(lines.min.x - physics.min.x) <= TOLERANCE);
        CHECK(std::abs(lines.min.y - physics.min.y) <= TOLERANCE);
        CHECK(std::abs(lines.min.z - physics.min.z) <= TOLERANCE);
        CHECK(std::abs(lines.max.x - physics.max.x) <= TOLERANCE);
        CHECK(std::abs(lines.max.y - physics.max.y) <= TOLERANCE);
        CHECK(std::abs(lines.max.z - physics.max.z) <= TOLERANCE);
    }

    // 球とカプセルは、斜めに回すと線の端が外接の箱に届かない。点を形の回転の逆で戻し、回転だけを無しにした体と比べる。
    void CheckSameBoundsWithoutRotation(const Physics::ShapeDesc& shape)
    {
        Physics::ShapeDesc unrotated = shape;
        unrotated.rotation = {};
        CheckSameBounds(GetBounds(Unrotate(MakeLines(shape), shape)), GetPhysicsBounds(unrotated));
    }
}

TEST_CASE("collider gizmo: box lines match the physics bounds")
{
    Scene::BoxCollider collider;
    collider.center = {0.5f, 1.0f, 0.0f};
    const auto shape = Scene::MakeShapeDesc(collider, MakeMatrix({2.0f, -0.5f, 1.0f}, TILTED));
    REQUIRE(shape.has_value());

    const std::vector<Float3> points = MakeLines(*shape);

    CHECK(points.size() == 24);
    // 8 つの角が線の端にあるので、ワールドの点をそのまま比べる。
    CheckSameBounds(GetBounds(points), GetPhysicsBounds(*shape));
}

TEST_CASE("collider gizmo: sphere lines match the physics bounds")
{
    Scene::SphereCollider collider;
    collider.center = {0.0f, 1.0f, 0.0f};
    const auto shape = Scene::MakeShapeDesc(collider, MakeMatrix({1.0f, -2.0f, 0.5f}, TILTED));
    REQUIRE(shape.has_value());
    // 半径は、いちばん大きい拡大（2）を掛けた 1。
    REQUIRE(shape->radius == doctest::Approx(1.0f));

    CHECK(MakeLines(*shape).size() == 384);
    CheckSameBoundsWithoutRotation(*shape);
}

TEST_CASE("collider gizmo: capsule lines match the physics bounds")
{
    for (const Scene::CapsuleDirection direction :
         {Scene::CapsuleDirection::XAxis, Scene::CapsuleDirection::YAxis, Scene::CapsuleDirection::ZAxis})
    {
        for (const Vector3& scale : {Vector3{1.0f, 1.0f, 1.0f}, Vector3{1.5f, 0.75f, 0.5f}})
        {
            for (const Vector3& degrees : {NO_ROTATION, TILTED})
            {
                CAPTURE(static_cast<int32_t>(direction));
                CAPTURE(scale.x);
                CAPTURE(degrees.x);
                Scene::CapsuleCollider collider;
                collider.center = {0.5f, 1.0f, 0.0f};
                // どの拡大でも、円筒の部分が残る値。
                collider.radius = 0.25f;
                collider.height = 2.0f;
                collider.direction = direction;
                const auto shape = Scene::MakeShapeDesc(collider, MakeMatrix(scale, degrees));
                REQUIRE(shape.has_value());
                REQUIRE(shape->half_height > 0.0f);

                CHECK(MakeLines(*shape).size() == 520);
                CheckSameBoundsWithoutRotation(*shape);
            }
        }
    }
}

TEST_CASE("collider gizmo: short capsule is a sphere")
{
    Scene::CapsuleCollider collider;
    collider.radius = 0.5f;
    collider.height = 0.4f;
    const auto shape = Scene::MakeShapeDesc(collider, MakeMatrix({1.0f, 1.0f, 1.0f}, NO_ROTATION));
    REQUIRE(shape.has_value());

    const std::vector<Float3> points = MakeLines(*shape);

    // 球の 192 本。
    CHECK(points.size() == 384);
    const Bounds bounds = GetBounds(points);
    CHECK(std::abs(bounds.max.x - bounds.min.x - 1.0f) <= TOLERANCE);
    CHECK(std::abs(bounds.max.y - bounds.min.y - 1.0f) <= TOLERANCE);
    CHECK(std::abs(bounds.max.z - bounds.min.z - 1.0f) <= TOLERANCE);
}

TEST_CASE("collider gizmo: mesh lines are unique edges")
{
    const Asset::ModelData model = Asset::BuiltinAssets::CreateModelData();
    const auto assets = Asset::BuiltinAssets::GetAssets();
    std::vector<Float3> vertices;
    std::vector<uint32_t> indices;
    for (size_t index = 0; index < model.meshes.size(); ++index)
    {
        if (assets[index].name != "Cube")
        {
            continue;
        }
        for (const Asset::MeshPrimitive& primitive : model.meshes[index].primitives)
        {
            const uint32_t base = static_cast<uint32_t>(vertices.size());
            for (const Asset::Vertex& vertex : primitive.vertices)
            {
                vertices.push_back(vertex.position);
            }
            for (const uint32_t vertex_index : primitive.indices)
            {
                indices.push_back(base + vertex_index);
            }
        }
    }
    REQUIRE(indices.size() == 36);

    const DirectX::XMVECTOR rotation = DirectX::XMQuaternionRotationRollPitchYaw(0.3f, 0.5f, 0.7f);
    const DirectX::XMVECTOR position = DirectX::XMVectorSet(3.0f, -2.0f, 5.0f, 0.0f);
    Physics::ShapeDesc shape;
    shape.type = Physics::ShapeType::Mesh;
    shape.position = {3.0f, -2.0f, 5.0f};
    DirectX::XMFLOAT4 stored_rotation;
    DirectX::XMStoreFloat4(&stored_rotation, rotation);
    shape.rotation = {stored_rotation.x, stored_rotation.y, stored_rotation.z, stored_rotation.w};

    size_t expected_points = 0;
    SUBCASE("triangles")
    {
        // 辺が 12 本と、面の対角線が 6 本。面ごとに分かれた頂点を、位置でまとめる。
        auto created = Physics::MeshShape::Create(vertices, indices, Vector3{1.0f, 1.0f, 1.0f}, false);
        REQUIRE(created.has_value());
        shape.mesh = *created;
        expected_points = 36;
    }
    SUBCASE("convex")
    {
        auto created = Physics::MeshShape::Create(vertices, indices, Vector3{1.0f, 1.0f, 1.0f}, true);
        REQUIRE(created.has_value());
        shape.mesh = *created;
        expected_points = 24;
    }

    const std::vector<Float3> points = MakeLines(shape);

    REQUIRE(points.size() == expected_points);
    for (const Float3& point : points)
    {
        bool is_corner = false;
        for (uint32_t corner = 0; corner < 8; ++corner)
        {
            const DirectX::XMVECTOR local =
                DirectX::XMVectorSet((corner & 1) != 0 ? 0.5f : -0.5f, (corner & 2) != 0 ? 0.5f : -0.5f,
                                     (corner & 4) != 0 ? 0.5f : -0.5f, 0.0f);
            DirectX::XMFLOAT3 world;
            DirectX::XMStoreFloat3(&world, DirectX::XMVectorAdd(DirectX::XMVector3Rotate(local, rotation), position));
            is_corner = is_corner || (std::abs(world.x - point.x) <= 0.001f && std::abs(world.y - point.y) <= 0.001f &&
                                      std::abs(world.z - point.z) <= 0.001f);
        }
        CHECK(is_corner);
    }
}
