#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include <DirectXMath.h>
#include <doctest/doctest.h>

#include "Asset/AssetRegistry.h"
#include "Asset/BuiltinAssets.h"
#include "Common/AllocationCounter.h"
#include "Core/Math.h"
#include "RenderPipeline/EditorOverlay/ColliderGizmoRenderer.h"
#include "RenderPipeline/RenderScene.h"
#include "Runtime/ColliderGizmoExtract.h"
#include "Runtime/PhysicsMeshLibrary.h"
#include "Runtime/RenderExtractSystem.h"
#include "Scene/Physics/MeshCollider.h"
#include "Scene/Physics/PhysicsHierarchy.h"
#include "Scene/Physics/PhysicsQueries.h"
#include "Scene/Physics/PhysicsTestScene.h"
#include "Scene/TransformSystem.h"

// 選んだエンティティの Collider を、線の形として集める。
namespace
{
    using namespace SDEngine;
    using SDEngine::Tests::PhysicsTestScene;

    constexpr float TOLERANCE = 0.001f;

    // RenderExtractContext を、テストの前とあとで空にする。
    struct ExtractContextGuard
    {
        ExtractContextGuard()
        {
            Reset();
        }
        ~ExtractContextGuard()
        {
            Reset();
        }
        ExtractContextGuard(const ExtractContextGuard&) = delete;
        ExtractContextGuard& operator=(const ExtractContextGuard&) = delete;

        static void Reset()
        {
            auto& context = GetRenderExtractContext();
            context.models = nullptr;
            context.volume_profiles = nullptr;
            context.selection.clear();
            context.scene = {};
        }
    };

    Quaternion EulerDegrees(float x, float y, float z)
    {
        DirectX::XMFLOAT4 stored;
        DirectX::XMStoreFloat4(&stored, DirectX::XMQuaternionRotationRollPitchYaw(DirectX::XMConvertToRadians(x),
                                                                                  DirectX::XMConvertToRadians(y),
                                                                                  DirectX::XMConvertToRadians(z)));
        return {stored.x, stored.y, stored.z, stored.w};
    }

    uint32_t CountColliders(PhysicsTestScene& scene, std::span<const Guid> selection)
    {
        std::vector<RenderPipeline::ColliderGizmoInput> out;
        ExtractColliderGizmos(scene.GetScene(), selection, out);
        return static_cast<uint32_t>(out.size());
    }

    // 線の形の値から、式で求めた外接の箱。
    Bounds ComputeBounds(const RenderPipeline::ColliderGizmoInput& input)
    {
        const DirectX::XMVECTOR rotation =
            DirectX::XMVectorSet(input.rotation.x, input.rotation.y, input.rotation.z, input.rotation.w);
        const std::array<float, 3> lengths =
            input.shape == RenderPipeline::ColliderGizmoShape::Box
                ? std::array<float, 3>{input.half_extents.x, input.half_extents.y, input.half_extents.z}
                : std::array<float, 3>{
                      0.0f, input.shape == RenderPipeline::ColliderGizmoShape::Capsule ? input.half_height : 0.0f,
                      0.0f};
        const float radius = input.shape == RenderPipeline::ColliderGizmoShape::Box ? 0.0f : input.radius;
        Float3 half = {radius, radius, radius};
        for (uint32_t axis = 0; axis < 3; ++axis)
        {
            DirectX::XMFLOAT3 rotated;
            DirectX::XMStoreFloat3(&rotated, DirectX::XMVector3Rotate(
                                                 DirectX::XMVectorSet(axis == 0 ? 1.0f : 0.0f, axis == 1 ? 1.0f : 0.0f,
                                                                      axis == 2 ? 1.0f : 0.0f, 0.0f),
                                                 rotation));
            half.x += std::abs(rotated.x) * lengths[axis];
            half.y += std::abs(rotated.y) * lengths[axis];
            half.z += std::abs(rotated.z) * lengths[axis];
        }
        Bounds bounds;
        bounds.Expand(Float3{input.position.x - half.x, input.position.y - half.y, input.position.z - half.z});
        bounds.Expand(Float3{input.position.x + half.x, input.position.y + half.y, input.position.z + half.z});
        return bounds;
    }
}

TEST_CASE("collider gizmo extract: selected and enabled only")
{
    PhysicsTestScene scene;
    const Scene::Entity parent = scene.Create("Parent", {0.0f, 0.0f, 0.0f});
    parent.Add(Scene::BoxCollider{});
    const Scene::Entity child = scene.CreateChild(parent, "Child", {1.0f, 0.0f, 0.0f});
    child.Add(Scene::BoxCollider{});
    const std::array<Guid, 1> parent_only = {parent.GetGuid()};
    const std::array<Guid, 1> child_only = {child.GetGuid()};

    // 子は、選んでいないので集めない。
    CHECK(CountColliders(scene, parent_only) == 1);

    parent.Get<Scene::BoxCollider>().enabled = false;
    CHECK(CountColliders(scene, parent_only) == 0);

    parent.Get<Scene::BoxCollider>().enabled = true;
    parent.Get<Scene::EntityInfo>().is_active = false;
    CHECK(CountColliders(scene, parent_only) == 0);

    // 子は自分ではアクティブでも、親が非アクティブなら集めない。
    CHECK(CountColliders(scene, child_only) == 0);
}

TEST_CASE("collider gizmo extract: world bounds match the physics body")
{
    const ExtractContextGuard guard;
    PhysicsTestScene scene;
    const Scene::Entity parent =
        scene.Create("Parent", {3.0f, 2.0f, -1.0f}, EulerDegrees(0.0f, 30.0f, 0.0f), {2.0f, 2.0f, 2.0f});
    const Scene::Entity child =
        scene.CreateChild(parent, "Child", {1.0f, 0.0f, 0.0f}, EulerDegrees(20.0f, 0.0f, 40.0f), {1.0f, -0.5f, 2.0f});
    SUBCASE("box")
    {
        Scene::BoxCollider collider;
        collider.center = {0.5f, 1.0f, 0.0f};
        child.Add(collider);
    }
    SUBCASE("sphere")
    {
        Scene::SphereCollider collider;
        collider.center = {0.5f, 1.0f, 0.0f};
        child.Add(collider);
    }
    SUBCASE("capsule")
    {
        Scene::CapsuleCollider collider;
        collider.center = {0.5f, 1.0f, 0.0f};
        collider.radius = 0.4f;
        collider.height = 2.0f;
        collider.direction = Scene::CapsuleDirection::XAxis;
        child.Add(collider);
    }
    GetRenderExtractContext().selection = {child.GetGuid()};

    scene.Step();

    const auto& colliders = GetRenderExtractContext().scene.colliders;
    REQUIRE(colliders.size() == 1);
    const Bounds lines = ComputeBounds(colliders[0]);
    const Bounds physics = scene.GetBounds(child);
    CHECK(std::abs(lines.min.x - physics.min.x) <= TOLERANCE);
    CHECK(std::abs(lines.min.y - physics.min.y) <= TOLERANCE);
    CHECK(std::abs(lines.min.z - physics.min.z) <= TOLERANCE);
    CHECK(std::abs(lines.max.x - physics.max.x) <= TOLERANCE);
    CHECK(std::abs(lines.max.y - physics.max.y) <= TOLERANCE);
    CHECK(std::abs(lines.max.z - physics.max.z) <= TOLERANCE);
}

TEST_CASE("collider gizmo extract: every collider of the entity")
{
    PhysicsTestScene scene;
    const Scene::Entity entity = scene.Create("Entity", {0.0f, 0.0f, 0.0f});
    Scene::BoxCollider trigger;
    trigger.is_trigger = true;
    entity.Add(trigger);
    entity.Add(Scene::SphereCollider{});
    entity.Add(Scene::CapsuleCollider{});
    const std::array<Guid, 1> selection = {entity.GetGuid()};

    CHECK(CountColliders(scene, selection) == 3);
}

TEST_CASE("collider gizmo extract: edit and play")
{
    const ExtractContextGuard guard;
    PhysicsTestScene scene;
    const Scene::Entity entity = scene.Create("Entity", {0.0f, 0.0f, 0.0f});
    entity.Add(Scene::BoxCollider{});
    GetRenderExtractContext().selection = {entity.GetGuid()};

    // 停止中（編集中）のフレーム。
    scene.GetRunner().Run(scene.GetScene(), Scene::FrameAdvance{.run_play_only = false},
                          SDEngine::Tests::PHYSICS_STEP_SECONDS);
    CHECK(GetRenderExtractContext().scene.colliders.size() == 1);

    GetRenderExtractContext().scene.colliders.clear();
    scene.Step();
    CHECK(GetRenderExtractContext().scene.colliders.size() == 1);
}

TEST_CASE("collider gizmo extract: no allocation in steady state")
{
    const ExtractContextGuard guard;
    PhysicsTestScene scene;
    for (int32_t index = 0; index < 3; ++index)
    {
        const Scene::Entity entity = scene.Create("Entity", {static_cast<float>(index) * 2.0f, 0.0f, 0.0f});
        entity.Add(Scene::BoxCollider{});
        GetRenderExtractContext().selection.push_back(entity.GetGuid());
    }
    RenderExtractSystem system;
    const auto run = [&]() {
        Scene::UpdateTransforms(scene.GetScene());
        Scene::SystemContext context{scene.GetScene(), {}};
        system.Update(context);
    };
    run();
    run();

    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    for (int32_t frame = 0; frame < 10; ++frame)
    {
        run();
    }
    const uint64_t after = SDEngine::Tests::GetThreadAllocationCount();

    CHECK(after == before);
    CHECK(GetRenderExtractContext().scene.colliders.size() == 3);
}

namespace
{
    AssetRef BuiltinMesh(std::string_view name)
    {
        for (const Asset::BuiltinAssetInfo& info : Asset::BuiltinAssets::GetAssets())
        {
            if (info.name == name)
            {
                return AssetRef{.guid = Asset::BuiltinAssets::GetGuid().GetGuid(), .file_id = info.file_id};
            }
        }
        FAIL("no builtin mesh has this name");
        return {};
    }

    Scene::MeshCollider MakeMeshCollider(std::string_view name)
    {
        Scene::MeshCollider collider;
        collider.mesh = BuiltinMesh(name);
        return collider;
    }

    Bounds GetLineBounds(const RenderPipeline::ColliderGizmoInput& input)
    {
        std::vector<Float3> points;
        RenderPipeline::AppendColliderLines(input, points);
        Bounds bounds;
        for (const Float3& point : points)
        {
            bounds.Expand(point);
        }
        return bounds;
    }

    // 上から下への線が、この Collider に当たるか。
    bool IsHit(PhysicsTestScene& scene, Scene::Entity collider)
    {
        const Vector3 position = scene.World(collider);
        const auto hit =
            Scene::Raycast(scene.GetScene(), Vector3{position.x + 0.1f, position.y + 50.0f, position.z + 0.2f},
                           Vector3{0.0f, -1.0f, 0.0f});
        return hit && hit->collider == collider.GetGuid();
    }
}

TEST_CASE("collider gizmo extract: mesh colliders")
{
    const ExtractContextGuard guard;
    const Asset::AssetRegistry registry;
    PhysicsMeshLibrary library(registry, {});
    PhysicsTestScene scene;
    const Scene::Entity parent =
        scene.Create("Parent", {3.0f, 2.0f, -1.0f}, EulerDegrees(0.0f, 30.0f, 0.0f), {2.0f, 2.0f, 2.0f});
    const Scene::Entity usable =
        scene.CreateChild(parent, "Usable", {1.0f, 0.0f, 0.0f}, EulerDegrees(20.0f, 0.0f, 40.0f), {1.0f, -0.5f, 2.0f});
    usable.Add(MakeMeshCollider("Cube"));
    // 回さない。Jolt は、回した凸の形の箱を、ローカルの箱を回して作るので、頂点の箱より大きくなる。
    const Scene::Entity convex = scene.Create("Convex", {40.0f, 0.0f, 0.0f}, {}, {2.0f, 0.5f, -1.0f});
    Scene::MeshCollider convex_collider = MakeMeshCollider("Sphere");
    convex_collider.convex = true;
    convex.Add(convex_collider);
    convex.Add(Scene::Rigidbody{.use_gravity = false});
    const Scene::Entity unusable = scene.Create("Unusable", {80.0f, 0.0f, 0.0f});
    unusable.Add(MakeMeshCollider("Plane"));
    unusable.Add(Scene::Rigidbody{.use_gravity = false});
    const Scene::Entity trigger = scene.Create("Trigger", {120.0f, 0.0f, 0.0f});
    Scene::MeshCollider trigger_collider = MakeMeshCollider("Plane");
    trigger_collider.is_trigger = true;
    trigger.Add(trigger_collider);
    const Scene::Entity empty = scene.Create("Empty", {160.0f, 0.0f, 0.0f});
    empty.Add(Scene::MeshCollider{});
    const Scene::Entity disabled = scene.Create("Disabled", {200.0f, 0.0f, 0.0f});
    Scene::MeshCollider disabled_collider = MakeMeshCollider("Cube");
    disabled_collider.enabled = false;
    disabled.Add(disabled_collider);
    GetRenderExtractContext().selection = {usable.GetGuid(),  convex.GetGuid(), unusable.GetGuid(),
                                           trigger.GetGuid(), empty.GetGuid(),  disabled.GetGuid()};

    scene.Step();

    const auto& colliders = GetRenderExtractContext().scene.colliders;
    REQUIRE(colliders.size() == 2);
    const std::array<Scene::Entity, 2> entities = {usable, convex};
    for (size_t index = 0; index < 2; ++index)
    {
        CAPTURE(index);
        CHECK(colliders[index].shape == RenderPipeline::ColliderGizmoShape::Mesh);
        const Bounds lines = GetLineBounds(colliders[index]);
        const Bounds physics = scene.GetBounds(entities[index]);
        CHECK(std::abs(lines.min.x - physics.min.x) <= TOLERANCE);
        CHECK(std::abs(lines.min.y - physics.min.y) <= TOLERANCE);
        CHECK(std::abs(lines.min.z - physics.min.z) <= TOLERANCE);
        CHECK(std::abs(lines.max.x - physics.max.x) <= TOLERANCE);
        CHECK(std::abs(lines.max.y - physics.max.y) <= TOLERANCE);
        CHECK(std::abs(lines.max.z - physics.max.z) <= TOLERANCE);
    }

    RenderExtractSystem system;
    const auto run = [&]() {
        Scene::UpdateTransforms(scene.GetScene());
        Scene::SystemContext context{scene.GetScene(), {}};
        system.Update(context);
    };
    run();
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    for (int32_t frame = 0; frame < 10; ++frame)
    {
        run();
    }
    const uint64_t after = SDEngine::Tests::GetThreadAllocationCount();
    CHECK(after == before);
    CHECK(GetRenderExtractContext().scene.colliders.size() == 2);
}

TEST_CASE("collider gizmo extract: mesh colliders follow the physics owner")
{
    const ExtractContextGuard guard;
    const Asset::AssetRegistry registry;
    PhysicsMeshLibrary library(registry, {});
    PhysicsTestScene scene;

    SUBCASE("an unusable rigidbody on the entity is skipped")
    {
        const Scene::Entity ancestor = scene.Create("Ancestor", {0.0f, 0.0f, 0.0f});
        ancestor.Add(Scene::Rigidbody{.is_kinematic = true});
        const Scene::Entity self = scene.CreateChild(ancestor, "Self", {0.0f, 0.0f, 0.0f});
        self.Add(Scene::Rigidbody{.mass = 0.0f});
        self.Add(MakeMeshCollider("Plane"));
        scene.Step();
        CHECK(CountColliders(scene, std::array{self.GetGuid()}) == 1);
        CHECK(IsHit(scene, self));
    }

    SUBCASE("the ancestor decides when the own rigidbody is unusable")
    {
        const Scene::Entity ancestor = scene.Create("Ancestor", {0.0f, 0.0f, 0.0f});
        ancestor.Add(Scene::Rigidbody{.use_gravity = false});
        const Scene::Entity self = scene.CreateChild(ancestor, "Self", {0.0f, 0.0f, 0.0f});
        self.Add(Scene::Rigidbody{.mass = 0.0f, .is_kinematic = true});
        self.Add(MakeMeshCollider("Plane"));
        scene.Step();
        CHECK(CountColliders(scene, std::array{self.GetGuid()}) == 0);
        CHECK_FALSE(IsHit(scene, self));
    }

    SUBCASE("a parent without a transform")
    {
        std::array<uint8_t, Guid::BYTE_COUNT> bytes{};
        bytes[15] = 0xEE;
        const auto parent = scene.GetScene().CreateEntity(Guid(bytes));
        REQUIRE(parent.has_value());
        const Scene::Entity self = scene.Create("Self", {0.0f, 0.0f, 0.0f});
        REQUIRE(scene.GetScene().SetParent(self, *parent, 0xffffffffu).has_value());
        self.Add(Scene::Rigidbody{.use_gravity = false});
        self.Add(MakeMeshCollider("Plane"));
        scene.Step();
        CHECK(CountColliders(scene, std::array{self.GetGuid()}) == 0);
        const auto hit = Scene::Raycast(scene.GetScene(), Vector3{0.1f, 50.0f, 0.2f}, Vector3{0.0f, -1.0f, 0.0f});
        CHECK_FALSE(hit.has_value());
    }

    SUBCASE("a parent with a zero scale")
    {
        const Scene::Entity parent = scene.Create("Parent", {0.0f, 0.0f, 0.0f}, {}, {0.0f, 1.0f, 1.0f});
        const Scene::Entity self = scene.CreateChild(parent, "Self", {0.0f, 0.0f, 0.0f});
        self.Add(Scene::Rigidbody{});
        self.Add(MakeMeshCollider("Plane"));
        Scene::UpdateTransforms(scene.GetScene());
        CHECK(Scene::FindOwnerRigidbody(scene.GetScene(), self) == nullptr);
    }
}
