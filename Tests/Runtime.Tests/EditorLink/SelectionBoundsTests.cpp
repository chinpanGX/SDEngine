#include <cmath>
#include <filesystem>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/AssetRegistry.h"
#include "Asset/BuiltinAssets.h"
#include "Common/TestGuid.h"
#include "Core/Math.h"
#include "EditorLink/SelectionBounds.h"
#include "EditorLink/UiSceneFixture.h"
#include "Runtime/ModelLibrary.h"
#include "Scene/MeshFilter.h"
#include "Scene/Scene.h"
#include "Scene/Transform.h"
#include "Scene/TransformSystem.h"

// F が使う、選択物の箱（ギズモの Center、ギズモの操作のテストも使う）。
namespace
{
    using SDEngine::AssetRef;
    using SDEngine::Bounds;
    using SDEngine::Float3;
    using SDEngine::Tests::TestGuid;

    constexpr float TOLERANCE = 1e-4f;

    // メッシュの参照が何であっても、半辺 0.5 の立方体のローカルの箱を返す（組み込みの Cube と同じ大きさ）。
    SDEngine::EditorLink::MeshBoundsFunction CubeBounds()
    {
        return [](const AssetRef&) -> std::optional<Bounds> {
            Bounds bounds;
            bounds.Expand(Float3{-0.5f, -0.5f, -0.5f});
            bounds.Expand(Float3{0.5f, 0.5f, 0.5f});
            return bounds;
        };
    }

    AssetRef AnyMesh()
    {
        return {.guid = TestGuid(500), .file_id = 1};
    }

    SDEngine::Scene::Entity AddEntity(SDEngine::Scene::Scene& scene, uint32_t id, const Float3& position,
                                      bool with_mesh)
    {
        auto entity = *scene.CreateEntity(TestGuid(id));
        entity.Add(SDEngine::Scene::Transform{.local_position = {position.x, position.y, position.z}});
        if (with_mesh)
        {
            entity.Add(SDEngine::Scene::MeshFilter{.mesh = AnyMesh()});
        }
        return entity;
    }

    void ExpectBounds(const Bounds& bounds, const Float3& min, const Float3& max)
    {
        REQUIRE_FALSE(bounds.IsEmpty());
        CHECK(std::abs(bounds.min.x - min.x) <= TOLERANCE);
        CHECK(std::abs(bounds.min.y - min.y) <= TOLERANCE);
        CHECK(std::abs(bounds.min.z - min.z) <= TOLERANCE);
        CHECK(std::abs(bounds.max.x - max.x) <= TOLERANCE);
        CHECK(std::abs(bounds.max.y - max.y) <= TOLERANCE);
        CHECK(std::abs(bounds.max.z - max.z) <= TOLERANCE);
    }
}

TEST_CASE("selection bounds use mesh bounds, a 1 m cube without a mesh, and merge several")
{
    SDEngine::Scene::Scene scene;
    AddEntity(scene, 1, {2, 0, 0}, true);
    AddEntity(scene, 2, {-2, 0, 0}, false);
    SDEngine::Scene::UpdateTransforms(scene);

    const std::vector<SDEngine::Guid> mesh_only = {TestGuid(1)};
    const std::vector<SDEngine::Guid> none_only = {TestGuid(2)};
    const std::vector<SDEngine::Guid> both = {TestGuid(1), TestGuid(2)};

    ExpectBounds(SDEngine::EditorLink::ComputeSelectionBounds(scene, mesh_only, CubeBounds()), {1.5f, -0.5f, -0.5f},
                 {2.5f, 0.5f, 0.5f});
    ExpectBounds(SDEngine::EditorLink::ComputeSelectionBounds(scene, none_only, CubeBounds()), {-2.5f, -0.5f, -0.5f},
                 {-1.5f, 0.5f, 0.5f});
    ExpectBounds(SDEngine::EditorLink::ComputeSelectionBounds(scene, both, CubeBounds()), {-2.5f, -0.5f, -0.5f},
                 {2.5f, 0.5f, 0.5f});
}

TEST_CASE("selection bounds transform the mesh box with the world matrix (scale and parent)")
{
    SDEngine::Scene::Scene scene;
    auto parent = AddEntity(scene, 1, {10, 0, 0}, false);
    auto child = AddEntity(scene, 2, {0, 3, 0}, true);
    child.Get<SDEngine::Scene::Transform>().local_scale = {2.0f, 4.0f, 6.0f};
    REQUIRE(scene.SetParent(child, parent, 0).has_value());
    SDEngine::Scene::UpdateTransforms(scene);

    const std::vector<SDEngine::Guid> selection = {TestGuid(2)};

    // 中心は (10, 3, 0)、半辺は (1, 2, 3)。
    ExpectBounds(SDEngine::EditorLink::ComputeSelectionBounds(scene, selection, CubeBounds()), {9.0f, 1.0f, -3.0f},
                 {11.0f, 5.0f, 3.0f});
}

TEST_CASE("a mesh that cannot be resolved falls back to the 1 m cube, and unknown GUIDs are skipped")
{
    SDEngine::Scene::Scene scene;
    AddEntity(scene, 1, {0, 0, 5}, true);
    SDEngine::Scene::UpdateTransforms(scene);
    const auto unresolved = [](const AssetRef&) -> std::optional<Bounds> { return std::nullopt; };

    ExpectBounds(
        SDEngine::EditorLink::ComputeSelectionBounds(scene, std::vector<SDEngine::Guid>{TestGuid(1)}, unresolved),
        {-0.5f, -0.5f, 4.5f}, {0.5f, 0.5f, 5.5f});
    ExpectBounds(SDEngine::EditorLink::ComputeSelectionBounds(
                     scene, std::vector<SDEngine::Guid>{TestGuid(99), TestGuid(1)}, unresolved),
                 {-0.5f, -0.5f, 4.5f}, {0.5f, 0.5f, 5.5f});
    CHECK(SDEngine::EditorLink::ComputeSelectionBounds(scene, std::vector<SDEngine::Guid>{TestGuid(99)}, unresolved)
              .IsEmpty());
    CHECK(SDEngine::EditorLink::ComputeSelectionBounds(scene, std::vector<SDEngine::Guid>{}, unresolved).IsEmpty());
}

TEST_CASE("the builtin Cube mesh has a unit-sized local box")
{
    SDEngine::Asset::AssetRegistry registry;
    SDEngine::ModelLibrary models(registry, std::filesystem::path());
    const SDEngine::Guid guid = SDEngine::Asset::BuiltinAssets::GetGuid().GetGuid();
    std::optional<SDEngine::ResolvedMesh> cube;
    for (const auto& asset : SDEngine::Asset::BuiltinAssets::GetAssets())
    {
        if (asset.kind == SDEngine::Asset::BuiltinAssetKind::Mesh && asset.name == "Cube")
        {
            cube = models.FindMesh({.guid = guid, .file_id = asset.file_id});
        }
    }
    REQUIRE(cube.has_value());

    const Bounds bounds = SDEngine::EditorLink::ComputeMeshLocalBounds(models.GetModel(cube->model).meshes[cube->mesh]);

    ExpectBounds(bounds, {-0.5f, -0.5f, -0.5f}, {0.5f, 0.5f, 0.5f});
}

TEST_CASE("ui: selection bounds cover the rect")
{
    SDEngine::Tests::UiSceneFixture fixture;
    const SDEngine::Scene::Entity element = fixture.MakeImage(fixture.MakeCanvas());
    fixture.Update();
    const std::vector<SDEngine::Guid> selection{element.GetGuid()};

    const Bounds bounds = SDEngine::EditorLink::ComputeSelectionBounds(fixture.scene, selection, CubeBounds());

    // 板の上の四角（左下が原点の px）。板は z=0 の平面。
    REQUIRE_FALSE(bounds.IsEmpty());
    CHECK(std::abs(bounds.min.x - 300.0f) <= 0.01f);
    CHECK(std::abs(bounds.min.y - 350.0f) <= 0.01f);
    CHECK(std::abs(bounds.min.z) <= 0.01f);
    CHECK(std::abs(bounds.max.x - 500.0f) <= 0.01f);
    CHECK(std::abs(bounds.max.y - 450.0f) <= 0.01f);
    CHECK(std::abs(bounds.max.z) <= 0.01f);
}

TEST_CASE("selection bounds: world ui")
{
    // Canvas は 400 x 200、位置 (0, 0, 4)、Y に 60 度、拡大 0.02。要素は 100 x 50 で、Canvas の中心から横に 50。
    SDEngine::Tests::UiSceneFixture fixture;
    SDEngine::Scene::Entity canvas = fixture.Make(std::nullopt, {.local_position = {0.0f, 0.0f, 4.0f},
                                                                 .local_rotation = {0.0f, 0.5f, 0.0f, 0.8660254f},
                                                                 .local_scale = {0.02f, 0.02f, 0.02f}});
    canvas.Add(SDEngine::Scene::RectTransform{.size_delta = {400.0f, 200.0f}});
    canvas.Add(SDEngine::Scene::Canvas{.render_mode = SDEngine::Scene::CanvasRenderMode::WorldSpace});
    const SDEngine::Scene::Entity element = fixture.MakeImage(
        canvas, SDEngine::Scene::RectTransform{.anchored_position = {50.0f, 0.0f}, .size_delta = {100.0f, 50.0f}});
    SDEngine::Scene::UpdateTransforms(fixture.scene);
    fixture.Update();

    const auto bounds =
        SDEngine::EditorLink::ComputeSelectionBounds(fixture.scene, std::vector<SDEngine::Guid>{element.GetGuid()}, {});

    constexpr float WORLD_TOLERANCE = 0.001f;
    CHECK(std::abs(bounds.min.x - 0.0f) <= WORLD_TOLERANCE);
    CHECK(std::abs(bounds.min.y + 0.5f) <= WORLD_TOLERANCE);
    CHECK(std::abs(bounds.min.z - 2.26795f) <= WORLD_TOLERANCE);
    CHECK(std::abs(bounds.max.x - 1.0f) <= WORLD_TOLERANCE);
    CHECK(std::abs(bounds.max.y - 0.5f) <= WORLD_TOLERANCE);
    CHECK(std::abs(bounds.max.z - 4.0f) <= WORLD_TOLERANCE);
}
