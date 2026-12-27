#include <doctest/doctest.h>

#include "Asset/BuiltinPrimitives.h"
#include "Scene/Physics/BoxCollider.h"
#include "Scene/Physics/PhysicsTestScene.h"
#include "Scene/Physics/SphereCollider.h"

// 作成メニューの Cube と Sphere は、Collider を既定値のまま付ける。既定値が内蔵のメッシュの大きさと合うことを確かめる。
namespace
{
    using SDEngine::Bounds;
    using SDEngine::Vector3;
    using namespace SDEngine::Tests;
    namespace Asset = SDEngine::Asset;

    constexpr float TOLERANCE = 0.0001f;

    Bounds ComputeBounds(const Asset::MeshData& mesh)
    {
        REQUIRE(mesh.primitives.size() == 1);
        Bounds bounds;
        for (const auto& vertex : mesh.primitives[0].vertices)
        {
            bounds.Expand(vertex.position);
        }
        return bounds;
    }
}

TEST_CASE("primitive colliders: default sizes match the builtin meshes")
{
    const Bounds cube = ComputeBounds(Asset::CreateCubeMesh());
    const SDEngine::Scene::BoxCollider box;
    CHECK(IsNear(GetSize(cube), box.size, TOLERANCE));
    CHECK(IsNear(GetCenter(cube), box.center, TOLERANCE));
    CHECK(IsNear(box.center, Vector3{}, TOLERANCE));

    const Bounds ball = ComputeBounds(Asset::CreateSphereMesh());
    const SDEngine::Scene::SphereCollider sphere;
    const float diameter = sphere.radius * 2.0f;
    CHECK(IsNear(GetSize(ball), Vector3{diameter, diameter, diameter}, TOLERANCE));
    CHECK(IsNear(GetCenter(ball), sphere.center, TOLERANCE));
    CHECK(IsNear(sphere.center, Vector3{}, TOLERANCE));
}
