#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

#include <DirectXMath.h>
#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "Core/Math.h"
#include "RenderPipeline/EditorOverlay/ColliderGizmoRenderer.h"
#include "RenderPipeline/RenderScene.h"
#include "Runtime/ColliderGizmoExtract.h"
#include "Runtime/RenderExtractSystem.h"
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
