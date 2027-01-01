#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include <Windows.h>

#include "Asset/AssetRegistry.h"
#include "Asset/BuiltinAssets.h"
#include "Common/AllocationCounter.h"
#include "Physics/PhysicsWorld.h"
#include "Runtime/ModelLibrary.h"
#include "Runtime/RenderExtractSystem.h"
#include "Scene/Camera.h"
#include "Scene/Hierarchy.h"
#include "Scene/MeshFilter.h"
#include "Scene/MeshRenderer.h"
#include "Scene/Physics/BoxCollider.h"
#include "Scene/Physics/PhysicsScene.h"
#include "Scene/Physics/PhysicsTestScene.h"
#include "Scene/Physics/Rigidbody.h"
#include "Scene/Physics/RigidbodyControl.h"
#include "Scene/SceneLoadOperation.h"
#include "Scene/SceneManagerTestScene.h"
#include "Scene/VirtualCamera.h"

// シーンを重ねる（LoadSceneMode::Additive）と、閉じる（UnloadSceneAsync）。
namespace
{
    using SDEngine::EntityRef;
    using SDEngine::FrameTiming;
    using SDEngine::Guid;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::EntityInfo;
    using SDEngine::Scene::LoadSceneMode;
    using SDEngine::Scene::PlayState;
    using SDEngine::Scene::RenderSettings;
    using SDEngine::Scene::Scene;
    using SDEngine::Scene::SceneEvent;
    using SDEngine::Scene::SceneEventType;
    using SDEngine::Scene::SceneInfo;
    using SDEngine::Scene::SceneLoadOperation;
    using SDEngine::Scene::SceneManager;
    using SDEngine::Scene::SystemContext;
    using SDEngine::Scene::Transform;
    using SDEngine::Scene::VirtualCamera;
    using SDEngine::Tests::MakeSceneYaml;
    using SDEngine::Tests::READY;
    using SDEngine::Tests::RunFramesUntil;
    using SDEngine::Tests::SCENE_A_COUNT;
    using SDEngine::Tests::SCENE_A_ENTITIES;
    using SDEngine::Tests::SCENE_B_COUNT;
    using SDEngine::Tests::SCENE_B_ENTITIES;
    using SDEngine::Tests::SceneLogCapture;
    using SDEngine::Tests::SceneSwitchFixture;
    using SDEngine::Tests::SwitchEntity;
    using SDEngine::Tests::TestGuid;
    using SDEngine::Tests::WaitUntil;

    using Operation = std::shared_ptr<SceneLoadOperation>;

    constexpr size_t INITIALIZATION = static_cast<size_t>(FrameTiming::Initialization);
    constexpr size_t SIMULATION = static_cast<size_t>(FrameTiming::Simulation);
    constexpr LoadSceneMode ADDITIVE = LoadSceneMode::Additive;

    constexpr uint32_t A1 = 101;
    constexpr uint32_t A2 = 102;
    constexpr uint32_t A3 = 103;
    constexpr uint32_t B1 = 201;
    constexpr uint32_t B2 = 202;
    constexpr uint32_t C1 = 301;
    constexpr uint32_t SCENE_C_COUNT = 1;
    const std::array<SwitchEntity, 1> SCENE_C_ENTITIES = {{
        {.id = C1, .name = "C1", .position = {0.0f, 0.0f, 3.0f}},
    }};
    // シーンごとに違う、環境光の強さ。
    constexpr float AMBIENT_A = 3.0f;
    constexpr float AMBIENT_B = 2.0f;
    constexpr float AMBIENT_C = 4.0f;

    constexpr std::string_view BOX_GUID = "aaaaaaaaaaaaaaaabbbbbbbbbbbbbbbb";
    constexpr std::string_view BOX_PREFAB_YAML = "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n"
                                                 "--- !u!1 &100\n"
                                                 "GameObject:\n"
                                                 "  serializedVersion: 1\n"
                                                 "  m_EntityGuid: 00000000000000010000000000000064\n"
                                                 "  m_Name: \"Box\"\n"
                                                 "  m_IsActive: 1\n"
                                                 "  m_TagString: \"Untagged\"\n"
                                                 "  m_Layer: 0\n"
                                                 "  m_StaticEditorFlags: 0\n"
                                                 "  m_Component:\n"
                                                 "  - component: {fileID: 500}\n"
                                                 "--- !u!4 &500\n"
                                                 "Transform:\n"
                                                 "  serializedVersion: 1\n"
                                                 "  m_GameObject: {fileID: 100}\n"
                                                 "  m_LocalPosition: {x: 0, y: 0, z: 0}\n"
                                                 "  m_LocalRotation: {x: 0, y: 0, z: 0, w: 1}\n"
                                                 "  m_LocalScale: {x: 1, y: 1, z: 1}\n"
                                                 "  m_Father: {fileID: 0}\n";

    [[nodiscard]] RenderSettings Ambient(float intensity)
    {
        RenderSettings settings;
        settings.ambient_intensity = intensity;
        return settings;
    }

    using Configure = std::function<void(Scene&)>;

    // A、B、C を一覧に足す。Instantiate が Box の Prefab を引けるようにする。
    void AddScenes(SceneSwitchFixture& fixture, const Configure& configure_a = {}, const Configure& configure_b = {})
    {
        fixture.AddScene("A", MakeSceneYaml(SCENE_A_ENTITIES, Ambient(AMBIENT_A), configure_a));
        fixture.AddScene("B", MakeSceneYaml(SCENE_B_ENTITIES, Ambient(AMBIENT_B), configure_b));
        fixture.AddScene("C", MakeSceneYaml(SCENE_C_ENTITIES, Ambient(AMBIENT_C)));
        fixture.sources.prefabs = [](std::string_view guid) -> std::optional<std::string> {
            return guid == BOX_GUID ? std::optional<std::string>(std::string(BOX_PREFAB_YAML)) : std::nullopt;
        };
    }

    // callback を Simulation で 1 回だけ呼ぶフレームを回す。
    void RunWith(SceneSwitchFixture& fixture, SceneSwitchFixture::Callback callback)
    {
        fixture.on_stage[SIMULATION] = std::move(callback);
        fixture.RunFrame();
        fixture.on_stage[SIMULATION] = nullptr;
    }

    // name を count 回足して、作り終えたフレームまで進める。
    void AddLoaded(SceneSwitchFixture& fixture, std::string_view name, uint32_t count = 1)
    {
        RunWith(fixture, [name, count](SystemContext& context) {
            for (uint32_t index = 0; index < count; ++index)
            {
                context.scene_manager->LoadScene(name, ADDITIVE);
            }
        });
        fixture.RunFrame();
    }

    // 一覧の index 番目を閉じる。行が無ければ、テストを失敗にして nullptr。
    Operation Unload(SystemContext& context, uint32_t index)
    {
        const SceneInfo* row = context.scene_manager->GetSceneAt(index);
        if (row == nullptr)
        {
            FAIL_CHECK("一覧に行が無い: " << index);
            return nullptr;
        }
        // 頼むと、一覧の行への参照が切れることがある。
        const SceneInfo target = *row;
        return context.scene_manager->UnloadSceneAsync(context.scene, target);
    }

    [[nodiscard]] bool Has(SceneSwitchFixture& fixture, uint32_t id)
    {
        return fixture.scene.FindEntity(TestGuid(id)).has_value();
    }

    [[nodiscard]] float AmbientOf(const Scene& scene)
    {
        return scene.GetRenderSettings().ambient_intensity;
    }

    // 名前が name のエンティティ。作った順。
    [[nodiscard]] std::vector<Entity> Named(Scene& scene, std::string_view name)
    {
        std::vector<Entity> found;
        scene.ForEach<EntityInfo>([&](Entity entity) {
            if (entity.Read<EntityInfo>().name == name)
            {
                found.push_back(entity);
            }
        });
        return found;
    }

    // 一覧を「A+ B-」の形にする。+ は is_loaded が真。
    [[nodiscard]] std::string ListOf(const SceneManager& manager)
    {
        std::string text;
        for (uint32_t index = 0; index < manager.GetSceneCount(); ++index)
        {
            const SceneInfo* row = manager.GetSceneAt(index);
            if (row == nullptr)
            {
                return text + " ?";
            }
            text += (index == 0 ? "" : " ") + row->name + (row->is_loaded ? "+" : "-");
        }
        return text;
    }

    // 知らせを「U:A- L:B+」の形にする。U は閉じた、L は読んだ。+ は is_loaded が真。
    [[nodiscard]] std::string EventsOf(const SceneManager& manager)
    {
        std::string text;
        for (const SceneEvent& event : manager.GetSceneEvents())
        {
            text += text.empty() ? "" : " ";
            text += event.type == SceneEventType::Unloaded ? "U:" : "L:";
            text += event.scene.name + (event.scene.is_loaded ? "+" : "-");
        }
        return text;
    }

    [[nodiscard]] std::set<std::string> GuidsOf(Scene& scene)
    {
        std::set<std::string> guids;
        scene.ForEach<EntityInfo>([&](Entity entity) { guids.insert(entity.GetGuid().ToString()); });
        return guids;
    }

    // fixture の Scene の代わりに、scene でフレームを回す（全体送りで Scene が替わった形）。
    void RunFrameOn(SceneSwitchFixture& fixture, Scene& scene)
    {
        fixture.scheduler.BeginFrame();
        fixture.runner->Run(scene, fixture.controller.BeginFrame(), fixture.delta_seconds, fixture.play_input);
        scene.FlushEntityCommands(fixture.sources.prefabs, fixture.sources.scripts);
    }

    [[nodiscard]] Guid InstantiateBox(SystemContext& context, const Guid& parent)
    {
        return context.scene.Instantiate(*Guid::Parse(BOX_GUID), {}, {}, parent);
    }

    [[nodiscard]] SDEngine::AssetRef CubeMesh()
    {
        SDEngine::AssetRef cube{.guid = SDEngine::Asset::BuiltinAssets::GetGuid().GetGuid()};
        for (const auto& asset : SDEngine::Asset::BuiltinAssets::GetAssets())
        {
            if (asset.kind == SDEngine::Asset::BuiltinAssetKind::Mesh && asset.name == "Cube")
            {
                cube.file_id = asset.file_id;
            }
        }
        return cube;
    }

    constexpr uint32_t CAMERA = 401;
    constexpr uint32_t CUBE_A = 402;
    constexpr uint32_t CUBE_B = 403;

    // A はカメラとメッシュ、B はメッシュだけ。
    void AddMeshScenes(SceneSwitchFixture& fixture)
    {
        const std::array<SwitchEntity, 2> rows_a = {{
            {.id = CAMERA, .name = "Camera", .position = {0.0f, 1.0f, -4.0f}},
            {.id = CUBE_A, .name = "CubeA", .position = {0.0f, 0.0f, 0.0f}},
        }};
        const std::array<SwitchEntity, 1> rows_b = {{
            {.id = CUBE_B, .name = "CubeB", .position = {3.0f, 0.0f, 0.0f}},
        }};
        const auto add_mesh = [](Scene& scene, uint32_t id) {
            const auto mesh = scene.FindEntity(TestGuid(id));
            mesh->Add(SDEngine::Scene::MeshFilter{.mesh = CubeMesh()});
            mesh->Add(SDEngine::Scene::MeshRenderer{.enabled = true});
        };
        fixture.AddScene("A", MakeSceneYaml(rows_a, {}, [&add_mesh](Scene& scene) {
                             scene.FindEntity(TestGuid(CAMERA))->Add(SDEngine::Scene::Camera{});
                             add_mesh(scene, CUBE_A);
                         }));
        fixture.AddScene("B", MakeSceneYaml(rows_b, {}, [&add_mesh](Scene& scene) { add_mesh(scene, CUBE_B); }));
    }

    // 描く並びから、id のエンティティの項目を引く。
    [[nodiscard]] const SDEngine::RenderPipeline::RenderMeshItem* MeshOf(SceneSwitchFixture& fixture, uint32_t id)
    {
        const auto entity = fixture.scene.FindEntity(TestGuid(id));
        if (!entity.has_value())
        {
            return nullptr;
        }
        const auto& meshes = SDEngine::GetRenderExtractContext().scene.meshes;
        const auto found =
            std::ranges::find(meshes, entity->GetPickId(), &SDEngine::RenderPipeline::RenderMeshItem::entity_index);
        return found == meshes.end() ? nullptr : &*found;
    }

    [[nodiscard]] bool IsSame(const SDEngine::Matrix4x4& left, const SDEngine::Matrix4x4& right)
    {
        return std::memcmp(&left, &right, sizeof(SDEngine::Matrix4x4)) == 0;
    }

    // 物理のシステムを回す。0.02 秒ちょうどの 1 フレームは、1 刻みになる。
    struct PhysicsAdditiveFixture
    {
        PhysicsAdditiveFixture() : test(true)
        {
            this->test.delta_seconds = SDEngine::Tests::PHYSICS_STEP_SECONDS;
        }

        SceneSwitchFixture test;
    };

    void AddBody(Scene& scene, uint32_t id)
    {
        const auto entity = scene.FindEntity(TestGuid(id));
        REQUIRE(entity.has_value());
        entity->Add(SDEngine::Scene::BoxCollider{});
        entity->Add(SDEngine::Scene::Rigidbody{.use_gravity = false});
    }
}

TEST_CASE("scene additive: the first scene stays active")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    fixture.Start("A");
    REQUIRE(AmbientOf(fixture.scene) == AMBIENT_A);
    uint32_t count_at_initialization = 0;
    fixture.on_stage[INITIALIZATION] = [&](SystemContext& context) {
        count_at_initialization = context.scene.GetEntityCount();
    };

    SUBCASE("LoadScene")
    {
        RunWith(fixture, [](SystemContext& context) { context.scene_manager->LoadScene("B", ADDITIVE); });
        CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT);
        fixture.RunFrame();
    }
    SUBCASE("LoadSceneAsync")
    {
        Operation operation;
        RunWith(fixture,
                [&](SystemContext& context) { operation = context.scene_manager->LoadSceneAsync("B", ADDITIVE); });
        CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT);
        REQUIRE(operation != nullptr);
        REQUIRE(RunFramesUntil(fixture, [&]() { return operation->IsDone(); }));
    }

    CHECK(count_at_initialization == SCENE_A_COUNT + SCENE_B_COUNT);
    CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT + SCENE_B_COUNT);
    CHECK(Has(fixture, A1));
    CHECK(Has(fixture, B1));
    CHECK(fixture.manager.GetActiveScene().name == "A");
    CHECK(AmbientOf(fixture.scene) == AMBIENT_A);
    CHECK(EventsOf(fixture.manager) == "L:B+");
}

TEST_CASE("scene additive: name, path and index accept the mode")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    fixture.Start("A");
    Operation operation;
    bool is_async = false;
    SceneSwitchFixture::Callback request;

    SUBCASE("LoadScene by name")
    {
        request = [](SystemContext& context) { context.scene_manager->LoadScene("B", ADDITIVE); };
    }
    SUBCASE("LoadScene by path")
    {
        request = [](SystemContext& context) {
            context.scene_manager->LoadScene(SceneSwitchFixture::PathOf("B"), ADDITIVE);
        };
    }
    SUBCASE("LoadScene by index")
    {
        request = [](SystemContext& context) { context.scene_manager->LoadScene(int32_t{1}, ADDITIVE); };
    }
    SUBCASE("LoadSceneAsync by name")
    {
        is_async = true;
        request = [&](SystemContext& context) { operation = context.scene_manager->LoadSceneAsync("B", ADDITIVE); };
    }
    SUBCASE("LoadSceneAsync by path")
    {
        is_async = true;
        request = [&](SystemContext& context) {
            operation = context.scene_manager->LoadSceneAsync(SceneSwitchFixture::PathOf("B"), ADDITIVE);
        };
    }
    SUBCASE("LoadSceneAsync by index")
    {
        is_async = true;
        request = [&](SystemContext& context) {
            operation = context.scene_manager->LoadSceneAsync(int32_t{1}, ADDITIVE);
        };
    }

    RunWith(fixture, request);
    if (is_async)
    {
        REQUIRE(operation != nullptr);
        REQUIRE(RunFramesUntil(fixture, [&]() { return operation->IsDone(); }));
    }
    else
    {
        fixture.RunFrame();
    }
    CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT + SCENE_B_COUNT);
}

TEST_CASE("scene additive: the same scene twice gives two")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture, {}, [](Scene& scene) {
        scene.FindEntity(TestGuid(B2))->Add(VirtualCamera{.tracking_target = EntityRef{TestGuid(B1)}});
    });
    fixture.Start("A");

    AddLoaded(fixture, "B", 2);

    REQUIRE(fixture.scene.GetEntityCount() == SCENE_A_COUNT + SCENE_B_COUNT * 2);
    CHECK(GuidsOf(fixture.scene).size() == SCENE_A_COUNT + SCENE_B_COUNT * 2);
    const std::vector<Entity> parents = Named(fixture.scene, "B1");
    const std::vector<Entity> children = Named(fixture.scene, "B2");
    REQUIRE(parents.size() == 2);
    REQUIRE(children.size() == 2);
    // 先の B は、ファイルの GUID のまま。
    CHECK(parents[0].GetGuid() == TestGuid(B1));
    CHECK(children[0].GetGuid() == TestGuid(B2));
    for (size_t index = 0; index < 2; ++index)
    {
        CAPTURE(index);
        REQUIRE(children[index].Has<SDEngine::Scene::Parent>());
        CHECK(children[index].Read<SDEngine::Scene::Parent>().parent == parents[index].GetGuid());
        CHECK(children[index].Read<VirtualCamera>().tracking_target.guid == parents[index].GetGuid());
    }
}

TEST_CASE("scene additive: adding the active scene keeps its unsaved values")
{
    constexpr float UNSAVED_X = 5.0f;
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    fixture.controller.SetState(PlayState::Stopped);
    fixture.Start("A");
    fixture.scene.FindEntity(TestGuid(A2))->Get<Transform>().local_position.x = UNSAVED_X;
    fixture.manager.SetStartScene(SceneSwitchFixture::PathOf("A"), SDEngine::Scene::StartSceneContents::Captured);
    fixture.RunFrame();
    fixture.controller.SetState(PlayState::Playing);

    AddLoaded(fixture, "A");

    REQUIRE(fixture.scene.GetEntityCount() == SCENE_A_COUNT * 2);
    const std::vector<Entity> found = Named(fixture.scene, "A2");
    REQUIRE(found.size() == 2);
    CHECK(found[0].Read<Transform>().local_position.x == UNSAVED_X);
    CHECK(found[1].Read<Transform>().local_position.x == UNSAVED_X);
}

TEST_CASE("scene additive: unloading removes only that scene")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    fixture.Start("A");
    RunWith(fixture, [](SystemContext& context) {
        context.scene_manager->DontDestroyOnLoad(*context.scene.FindEntity(TestGuid(A1)));
    });
    AddLoaded(fixture, "B", 2);
    const std::vector<Entity> parents = Named(fixture.scene, "B1");
    REQUIRE(parents.size() == 2);
    const Guid second_parent = parents[1].GetGuid();
    const Guid second_child = Named(fixture.scene, "B2").at(1).GetGuid();
    Guid box;
    RunWith(fixture, [&](SystemContext& context) { box = InstantiateBox(context, second_parent); });
    constexpr uint32_t ALL = SCENE_A_COUNT + SCENE_B_COUNT * 2 + 1;
    REQUIRE(fixture.scene.GetEntityCount() == ALL);
    REQUIRE(fixture.manager.GetSceneCount() == 3);
    const uint32_t second_handle = fixture.manager.GetSceneAt(2)->handle;

    Operation operation;
    RunWith(fixture, [&](SystemContext& context) { operation = Unload(context, 2); });
    REQUIRE(operation != nullptr);
    CHECK(fixture.scene.GetEntityCount() == ALL);
    CHECK_FALSE(operation->IsDone());

    fixture.RunFrame();
    CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT + SCENE_B_COUNT);
    CHECK_FALSE(fixture.scene.FindEntity(second_parent).has_value());
    CHECK_FALSE(fixture.scene.FindEntity(second_child).has_value());
    CHECK_FALSE(fixture.scene.FindEntity(box).has_value());
    for (const uint32_t id : {A1, A2, A3, B1, B2})
    {
        CAPTURE(id);
        CHECK(Has(fixture, id));
    }
    CHECK(EventsOf(fixture.manager) == "U:B-");
    REQUIRE(fixture.manager.GetSceneEvents().size() == 1);
    CHECK(fixture.manager.GetSceneEvents()[0].scene.handle == second_handle);
    CHECK(operation->IsDone());
}

TEST_CASE("scene additive: unloading the start scene keeps the kept entities")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    fixture.Start("A");
    RunWith(fixture, [](SystemContext& context) {
        context.scene_manager->DontDestroyOnLoad(*context.scene.FindEntity(TestGuid(A1)));
    });
    AddLoaded(fixture, "B");

    Operation operation;
    std::string active_after_call;
    float ambient_after_call = 0.0f;
    RunWith(fixture, [&](SystemContext& context) {
        operation = Unload(context, 0);
        active_after_call = context.scene_manager->GetActiveScene().name;
        ambient_after_call = AmbientOf(context.scene);
    });
    REQUIRE(operation != nullptr);
    CHECK(active_after_call == "B");
    CHECK(ambient_after_call == AMBIENT_B);
    CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT + SCENE_B_COUNT);

    fixture.RunFrame();
    CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT + SCENE_B_COUNT - 1);
    CHECK_FALSE(Has(fixture, A2));
    for (const uint32_t id : {A1, A3, B1, B2})
    {
        CAPTURE(id);
        CHECK(Has(fixture, id));
    }
    CHECK(fixture.manager.GetActiveScene().name == "B");
    CHECK(AmbientOf(fixture.scene) == AMBIENT_B);
}

TEST_CASE("scene additive: entities made around an unload")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    fixture.Start("A");
    AddLoaded(fixture, "B");

    Operation operation;
    Guid before;
    Guid after;
    Guid child;
    RunWith(fixture, [&](SystemContext& context) {
        before = InstantiateBox(context, Guid());
        operation = Unload(context, 0);
        after = InstantiateBox(context, Guid());
        child = InstantiateBox(context, TestGuid(A2));
        context.scene_manager->DontDestroyOnLoad(*context.scene.FindEntity(TestGuid(A1)));
    });
    REQUIRE(operation != nullptr);
    REQUIRE(fixture.scene.GetEntityCount() == SCENE_A_COUNT + SCENE_B_COUNT + 3);

    fixture.RunFrame();
    // 閉じる前に作った物と、閉じるシーンの物の子は、一緒に消える。
    CHECK_FALSE(fixture.scene.FindEntity(before).has_value());
    CHECK_FALSE(fixture.scene.FindEntity(child).has_value());
    CHECK_FALSE(Has(fixture, A2));
    CHECK(fixture.scene.FindEntity(after).has_value());
    for (const uint32_t id : {A1, A3, B1, B2})
    {
        CAPTURE(id);
        CHECK(Has(fixture, id));
    }
    CHECK(fixture.scene.GetEntityCount() == 5);
}

TEST_CASE("scene additive: references into an unloaded scene become empty")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    fixture.Start("A");
    AddLoaded(fixture, "B");
    // ほかのシーンへの参照は、ファイルに書けない。実行中に入れる。
    fixture.scene.FindEntity(TestGuid(A2))->Add(VirtualCamera{.tracking_target = EntityRef{TestGuid(B1)}});
    const auto target = [&fixture]() {
        return fixture.scene.FindEntity(TestGuid(A2))->Read<VirtualCamera>().tracking_target.guid;
    };
    REQUIRE(target() == TestGuid(B1));

    Operation operation;
    RunWith(fixture, [&](SystemContext& context) { operation = Unload(context, 1); });
    REQUIRE(operation != nullptr);
    fixture.RunFrame();
    REQUIRE_FALSE(Has(fixture, B1));
    CHECK(target() == Guid());

    // 同じ GUID のエンティティが戻っても、前の参照は戻らない。
    AddLoaded(fixture, "B");
    REQUIRE(Has(fixture, B1));
    CHECK(target() == Guid());
}

TEST_CASE("scene additive: a reloaded body starts at rest")
{
    PhysicsAdditiveFixture fixture;
    AddScenes(fixture.test, {}, [](Scene& scene) { AddBody(scene, B1); });
    fixture.test.Start("A");
    AddLoaded(fixture.test, "B");
    fixture.test.RunFrame();
    const auto velocity = [&fixture]() {
        const auto entity = fixture.test.scene.FindEntity(TestGuid(B1));
        REQUIRE(entity.has_value());
        return SDEngine::Scene::RigidbodyControl(fixture.test.scene, *entity).GetLinearVelocity();
    };

    Operation operation;
    RunWith(fixture.test, [&](SystemContext& context) {
        SDEngine::Scene::RigidbodyControl(context.scene, *context.scene.FindEntity(TestGuid(B1)))
            .SetLinearVelocity({5.0f, 0.0f, 0.0f});
        operation = Unload(context, 1);
        context.scene_manager->LoadScene("B", ADDITIVE);
    });
    REQUIRE(operation != nullptr);

    fixture.test.RunFrame();
    REQUIRE(operation->IsDone());
    REQUIRE(fixture.test.scene.GetEntityCount() == SCENE_A_COUNT + SCENE_B_COUNT);
    const SDEngine::Vector3 after = velocity();
    CHECK(after.x == 0.0f);
    CHECK(after.y == 0.0f);
    CHECK(after.z == 0.0f);
}

TEST_CASE("scene additive: the last scene cannot be unloaded")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    fixture.Start("A");
    SUBCASE("only the scene")
    {
    }
    SUBCASE("with a kept entity")
    {
        RunWith(fixture, [](SystemContext& context) {
            context.scene_manager->DontDestroyOnLoad(*context.scene.FindEntity(TestGuid(A1)));
        });
    }

    SceneLogCapture log;
    Operation operation = std::make_shared<SceneLoadOperation>();
    RunWith(fixture, [&](SystemContext& context) { operation = Unload(context, 0); });
    CHECK(operation == nullptr);
    CHECK(log.warnings.size() == 1);
    CHECK(log.errors.empty());

    fixture.RunFrame();
    CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT);
    CHECK(fixture.manager.GetSceneCount() == 1);
    CHECK(log.warnings.size() == 1);
}

TEST_CASE("scene additive: only loaded scenes count for the last one")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    fixture.Start("A");
    // 断られるはずの呼び出しの結果。nullptr になれば、断られた。
    Operation refused = std::make_shared<SceneLoadOperation>();
    Operation accepted;
    std::optional<SceneLogCapture> log;

    SUBCASE("A then B")
    {
        AddLoaded(fixture, "B");
        log.emplace();
        RunWith(fixture, [&](SystemContext& context) {
            accepted = Unload(context, 0);
            refused = Unload(context, 1);
        });
        CHECK(accepted != nullptr);
        fixture.RunFrame();
        CHECK(fixture.scene.GetEntityCount() == SCENE_B_COUNT);
        CHECK(Has(fixture, B1));
    }
    SUBCASE("B then A")
    {
        AddLoaded(fixture, "B");
        log.emplace();
        RunWith(fixture, [&](SystemContext& context) {
            accepted = Unload(context, 1);
            refused = Unload(context, 0);
        });
        CHECK(accepted != nullptr);
        fixture.RunFrame();
        CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT);
        CHECK(Has(fixture, A1));
    }
    SUBCASE("a held load does not count")
    {
        Operation held;
        RunWith(fixture, [&](SystemContext& context) {
            held = context.scene_manager->LoadSceneAsync("B", ADDITIVE);
            if (held != nullptr)
            {
                held->SetSceneActivationAllowed(false);
            }
        });
        REQUIRE(held != nullptr);
        REQUIRE(RunFramesUntil(fixture, [&]() { return held->GetProgress() >= READY; }));
        log.emplace();
        RunWith(fixture, [&](SystemContext& context) { refused = Unload(context, 0); });
        fixture.RunFrame();
        fixture.RunFrame();
        held->SetSceneActivationAllowed(true);
        fixture.RunFrame();
        CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT + SCENE_B_COUNT);
    }
    SUBCASE("a scene added in the same frame does not count")
    {
        log.emplace();
        RunWith(fixture, [&](SystemContext& context) {
            context.scene_manager->LoadScene("B", ADDITIVE);
            refused = Unload(context, 0);
        });
        fixture.RunFrame();
        CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT + SCENE_B_COUNT);
    }
    SUBCASE("a single load in the same frame does not count")
    {
        log.emplace();
        RunWith(fixture, [&](SystemContext& context) {
            context.scene_manager->LoadScene("C");
            refused = Unload(context, 0);
        });
        fixture.RunFrame();
        CHECK(fixture.scene.GetEntityCount() == SCENE_C_COUNT);
        CHECK(Has(fixture, C1));
    }

    CHECK(refused == nullptr);
    REQUIRE(log.has_value());
    CHECK(log->warnings.size() == 1);
    CHECK(log->errors.empty());
}

TEST_CASE("scene additive: a scene that cannot be unloaded returns null")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    fixture.Start("A");
    Operation refused = std::make_shared<SceneLoadOperation>();
    std::optional<SceneLogCapture> log;
    size_t expected_errors = 0;
    uint32_t unloaded_events = 0;
    fixture.on_stage[INITIALIZATION] = [&](SystemContext& context) {
        for (const SceneEvent& event : context.scene_manager->GetSceneEvents())
        {
            unloaded_events += event.type == SceneEventType::Unloaded ? 1 : 0;
        }
    };

    SUBCASE("a closed scene")
    {
        AddLoaded(fixture, "B");
        const SceneInfo closed = *fixture.manager.GetSceneAt(1);
        Operation first;
        RunWith(fixture, [&](SystemContext& context) { first = Unload(context, 1); });
        REQUIRE(first != nullptr);
        fixture.RunFrame();
        REQUIRE(first->IsDone());
        log.emplace();
        RunWith(fixture, [&](SystemContext& context) {
            refused = context.scene_manager->UnloadSceneAsync(context.scene, closed);
        });
        expected_errors = 1;
        CHECK(unloaded_events == 1);
    }
    SUBCASE("twice in one frame")
    {
        AddLoaded(fixture, "B");
        Operation first;
        log.emplace();
        RunWith(fixture, [&](SystemContext& context) {
            first = Unload(context, 1);
            refused = Unload(context, 1);
        });
        REQUIRE(first != nullptr);
        fixture.RunFrame();
        fixture.RunFrame();
        CHECK(first->IsDone());
        CHECK(unloaded_events == 1);
        CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT);
    }
    SUBCASE("again while it waits behind a held load")
    {
        AddLoaded(fixture, "B");
        Operation held;
        Operation first;
        log.emplace();
        RunWith(fixture, [&](SystemContext& context) {
            held = context.scene_manager->LoadSceneAsync("C", ADDITIVE);
            if (held != nullptr)
            {
                held->SetSceneActivationAllowed(false);
            }
            first = Unload(context, 1);
        });
        REQUIRE(held != nullptr);
        REQUIRE(first != nullptr);
        fixture.RunFrame();
        fixture.RunFrame();
        RunWith(fixture, [&](SystemContext& context) { refused = Unload(context, 1); });
        held->SetSceneActivationAllowed(true);
        REQUIRE(RunFramesUntil(fixture, [&]() { return first->IsDone(); }));
        fixture.RunFrame();
        CHECK(unloaded_events == 1);
        CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT + SCENE_C_COUNT);
    }
    SUBCASE("a scene that is still loading in the background")
    {
        Operation loading;
        log.emplace();
        RunWith(fixture, [&](SystemContext& context) {
            loading = context.scene_manager->LoadSceneAsync("B", ADDITIVE);
            refused = Unload(context, 1);
        });
        REQUIRE(loading != nullptr);
        REQUIRE(RunFramesUntil(fixture, [&]() { return loading->IsDone(); }));
        CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT + SCENE_B_COUNT);
    }
    SUBCASE("a scene added in the same frame")
    {
        log.emplace();
        RunWith(fixture, [&](SystemContext& context) {
            context.scene_manager->LoadScene("B", ADDITIVE);
            refused = Unload(context, 1);
        });
        fixture.RunFrame();
        CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT + SCENE_B_COUNT);
    }

    CHECK(refused == nullptr);
    REQUIRE(log.has_value());
    CHECK(log->warnings.empty());
    CHECK(log->errors.size() == expected_errors);
}

TEST_CASE("scene additive: unload after a single load completes")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    fixture.Start("A");
    AddLoaded(fixture, "B");
    Operation operation;
    std::string expected_events;

    SUBCASE("the single load, then an added scene")
    {
        RunWith(fixture, [&](SystemContext& context) {
            context.scene_manager->LoadScene("C");
            operation = Unload(context, 1);
        });
        expected_events = "U:A- U:B- L:C+";
    }
    SUBCASE("the single load, then the active scene")
    {
        RunWith(fixture, [&](SystemContext& context) {
            context.scene_manager->LoadScene("C");
            operation = Unload(context, 0);
        });
        expected_events = "U:A- U:B- L:C+";
    }
    SUBCASE("an added scene, then the single load")
    {
        RunWith(fixture, [&](SystemContext& context) {
            operation = Unload(context, 1);
            context.scene_manager->LoadScene("C");
        });
        expected_events = "U:B- U:A- L:C+";
    }

    REQUIRE(operation != nullptr);
    fixture.RunFrame();
    CHECK(fixture.scene.GetEntityCount() == SCENE_C_COUNT);
    CHECK(Has(fixture, C1));
    CHECK(operation->IsDone());
    CHECK(AmbientOf(fixture.scene) == AMBIENT_C);
    CHECK(EventsOf(fixture.manager) == expected_events);
    CHECK(ListOf(fixture.manager) == "C+");
    CHECK(fixture.manager.GetActiveScene().name == "C");
}

TEST_CASE("scene additive: unload ignores the activation flag")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    fixture.Start("A");
    AddLoaded(fixture, "B");

    Operation unloading;
    Operation loading;
    RunWith(fixture, [&](SystemContext& context) {
        unloading = Unload(context, 1);
        if (unloading != nullptr)
        {
            unloading->SetSceneActivationAllowed(false);
        }
        loading = context.scene_manager->LoadSceneAsync("C", ADDITIVE);
    });
    REQUIRE(unloading != nullptr);
    REQUIRE(loading != nullptr);

    fixture.RunFrame();
    CHECK_FALSE(Has(fixture, B1));
    CHECK(unloading->IsDone());
    REQUIRE(RunFramesUntil(fixture, [&]() { return loading->IsDone(); }));
    CHECK(Has(fixture, C1));
    CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT + SCENE_C_COUNT);
}

TEST_CASE("scene additive: a full resend drops a waiting unload")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    fixture.Start("A");
    AddLoaded(fixture, "B");

    Operation held;
    Operation unloading;
    RunWith(fixture, [&](SystemContext& context) {
        held = context.scene_manager->LoadSceneAsync("C", ADDITIVE);
        if (held != nullptr)
        {
            held->SetSceneActivationAllowed(false);
        }
        unloading = Unload(context, 0);
    });
    REQUIRE(held != nullptr);
    REQUIRE(unloading != nullptr);
    REQUIRE(RunFramesUntil(fixture, [&]() { return held->GetProgress() >= READY; }));
    REQUIRE_FALSE(unloading->IsDone());

    // 全体送りで、Scene が A の新しいものに替わった形。再生は続いている。
    Scene resent;
    REQUIRE(SDEngine::Scene::LoadSceneYaml(resent, fixture.texts.at(SceneSwitchFixture::PathOf("A")),
                                           fixture.sources.prefabs, fixture.sources.scripts)
                .has_value());
    RunFrameOn(fixture, resent);
    held->SetSceneActivationAllowed(true);
    REQUIRE(WaitUntil([&]() {
        if (unloading->IsDone() && held->IsDone())
        {
            return true;
        }
        RunFrameOn(fixture, resent);
        return false;
    }));

    CHECK(resent.GetEntityCount() == SCENE_A_COUNT + SCENE_C_COUNT);
    for (const uint32_t id : {A1, A2, A3, C1})
    {
        CAPTURE(id);
        CHECK(resent.FindEntity(TestGuid(id)).has_value());
    }
    CHECK(fixture.manager.GetActiveScene().name == "A");
    CHECK(ListOf(fixture.manager) == "A+ C+");
    CHECK(unloading->IsDone());
}

TEST_CASE("scene additive: a single load closes every scene")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    fixture.Start("A");
    AddLoaded(fixture, "B", 2);
    RunWith(fixture, [](SystemContext& context) {
        context.scene_manager->DontDestroyOnLoad(*context.scene.FindEntity(TestGuid(A1)));
    });

    SUBCASE("LoadScene")
    {
        RunWith(fixture, [](SystemContext& context) { context.scene_manager->LoadScene("B"); });
        fixture.RunFrame();
    }
    SUBCASE("LoadSceneAsync")
    {
        Operation operation;
        RunWith(fixture, [&](SystemContext& context) { operation = context.scene_manager->LoadSceneAsync("B"); });
        REQUIRE(operation != nullptr);
        REQUIRE(RunFramesUntil(fixture, [&]() { return operation->IsDone(); }));
    }

    // 残した A1 と A3、読んだ B の 2 個。
    CHECK(fixture.scene.GetEntityCount() == 2 + SCENE_B_COUNT);
    CHECK(Has(fixture, A1));
    CHECK(Has(fixture, A3));
    CHECK_FALSE(Has(fixture, A2));
    CHECK(Named(fixture.scene, "B1").size() == 1);
    CHECK(fixture.manager.GetSceneCount() == 1);
    CHECK(ListOf(fixture.manager) == "B+");
    CHECK(EventsOf(fixture.manager) == "U:A- U:B- U:B- L:B+");
    CHECK(AmbientOf(fixture.scene) == AMBIENT_B);
    CHECK(fixture.manager.GetSwitchCount() == 1);
}

TEST_CASE("scene additive: extraction keeps the previous frame")
{
    SDEngine::Asset::AssetRegistry registry;
    SDEngine::ModelLibrary models(registry, std::filesystem::path());
    SDEngine::RenderExtractContext& extract = SDEngine::GetRenderExtractContext();
    extract.models = &models;
    {
        SceneSwitchFixture fixture(true);
        AddMeshScenes(fixture);
        fixture.Start("A");
        bool is_requested = false;
        fixture.on_stage[SIMULATION] = [&is_requested](SystemContext& context) {
            context.scene.FindEntity(TestGuid(CUBE_A))->Get<Transform>().local_position.x += 1.0f;
            if (!is_requested)
            {
                is_requested = true;
                context.scene_manager->LoadScene("B", ADDITIVE);
            }
        };

        fixture.RunFrame();
        REQUIRE(extract.scene.camera.has_value());
        REQUIRE(MeshOf(fixture, CUBE_A) != nullptr);
        const SDEngine::Matrix4x4 world_before = MeshOf(fixture, CUBE_A)->world;

        // 足したフレーム。A のカメラとメッシュは、前のフレームの値を使い続ける。
        fixture.RunFrame();
        REQUIRE(extract.scene.camera.has_value());
        CHECK(extract.scene.camera->previous_camera.has_value());
        const auto* cube_a = MeshOf(fixture, CUBE_A);
        const auto* cube_b = MeshOf(fixture, CUBE_B);
        REQUIRE(cube_a != nullptr);
        REQUIRE(cube_b != nullptr);
        CHECK(IsSame(cube_a->previous_world, world_before));
        CHECK_FALSE(IsSame(cube_a->previous_world, cube_a->world));
        CHECK(IsSame(cube_b->previous_world, cube_b->world));
        CHECK(fixture.manager.GetSwitchCount() == 0);
    }
    extract.models = nullptr;
    extract.scene = {};
}

TEST_CASE("scene additive: a scene reloaded in one frame has no old motion")
{
    SDEngine::Asset::AssetRegistry registry;
    SDEngine::ModelLibrary models(registry, std::filesystem::path());
    SDEngine::RenderExtractContext& extract = SDEngine::GetRenderExtractContext();
    extract.models = &models;
    {
        SceneSwitchFixture fixture(true);
        AddMeshScenes(fixture);
        fixture.Start("A");
        const SceneSwitchFixture::Callback move_a = [](SystemContext& context) {
            context.scene.FindEntity(TestGuid(CUBE_A))->Get<Transform>().local_position.x += 1.0f;
        };
        RunWith(fixture, [&](SystemContext& context) {
            move_a(context);
            context.scene_manager->LoadScene("B", ADDITIVE);
        });
        RunWith(fixture, move_a);
        REQUIRE(MeshOf(fixture, CUBE_B) != nullptr);

        Operation operation;
        RunWith(fixture, [&](SystemContext& context) {
            move_a(context);
            context.scene.FindEntity(TestGuid(CUBE_B))->Get<Transform>().local_position.x = 10.0f;
            operation = Unload(context, 1);
            context.scene_manager->LoadScene("B", ADDITIVE);
        });
        REQUIRE(operation != nullptr);
        REQUIRE(MeshOf(fixture, CUBE_A) != nullptr);
        const SDEngine::Matrix4x4 world_before = MeshOf(fixture, CUBE_A)->world;

        // 閉じて作り直したフレーム。GUID が同じでも、前の実体の行列を使わない。
        RunWith(fixture, move_a);
        REQUIRE(operation->IsDone());
        const auto* cube_a = MeshOf(fixture, CUBE_A);
        const auto* cube_b = MeshOf(fixture, CUBE_B);
        REQUIRE(cube_a != nullptr);
        REQUIRE(cube_b != nullptr);
        CHECK(IsSame(cube_b->previous_world, cube_b->world));
        CHECK(IsSame(cube_a->previous_world, world_before));
        CHECK_FALSE(IsSame(cube_a->previous_world, cube_a->world));
    }
    extract.models = nullptr;
    extract.scene = {};
}

TEST_CASE("scene additive: the list includes loading and closing scenes")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    fixture.Start("A");
    REQUIRE(ListOf(fixture.manager) == "A+");
    CHECK(fixture.manager.GetSceneAt(0)->handle == 0);

    SUBCASE("a single LoadScene")
    {
        RunWith(fixture, [](SystemContext& context) { context.scene_manager->LoadScene("B"); });
        CHECK(ListOf(fixture.manager) == "A+ B-");
        const uint32_t handle = fixture.manager.GetSceneAt(1) != nullptr ? fixture.manager.GetSceneAt(1)->handle : 0;
        CHECK(handle != 0);
        fixture.RunFrame();
        CHECK(ListOf(fixture.manager) == "B+");
        CHECK(fixture.manager.GetSceneAt(0)->handle == handle);
    }
    SUBCASE("a single LoadSceneAsync")
    {
        Operation operation;
        RunWith(fixture, [&](SystemContext& context) { operation = context.scene_manager->LoadSceneAsync("B"); });
        REQUIRE(operation != nullptr);
        CHECK(ListOf(fixture.manager) == "A+ B-");
        REQUIRE(RunFramesUntil(fixture, [&]() { return operation->IsDone(); }));
        CHECK(ListOf(fixture.manager) == "B+");
    }
    SUBCASE("an additive LoadScene")
    {
        RunWith(fixture, [](SystemContext& context) { context.scene_manager->LoadScene("B", ADDITIVE); });
        CHECK(ListOf(fixture.manager) == "A+ B-");
        fixture.RunFrame();
        CHECK(ListOf(fixture.manager) == "A+ B+");
    }
    SUBCASE("a held additive LoadSceneAsync")
    {
        Operation operation;
        RunWith(fixture, [&](SystemContext& context) {
            operation = context.scene_manager->LoadSceneAsync("B", ADDITIVE);
            if (operation != nullptr)
            {
                operation->SetSceneActivationAllowed(false);
            }
        });
        REQUIRE(operation != nullptr);
        CHECK(ListOf(fixture.manager) == "A+ B-");
        const uint32_t handle = fixture.manager.GetSceneAt(1) != nullptr ? fixture.manager.GetSceneAt(1)->handle : 0;
        REQUIRE(RunFramesUntil(fixture, [&]() { return operation->GetProgress() >= READY; }));
        for (uint32_t frame = 0; frame < 5; ++frame)
        {
            fixture.RunFrame();
            CHECK(ListOf(fixture.manager) == "A+ B-");
        }
        operation->SetSceneActivationAllowed(true);
        fixture.RunFrame();
        CHECK(ListOf(fixture.manager) == "A+ B+");
        CHECK(fixture.manager.GetSceneAt(1)->handle == handle);
    }
    SUBCASE("a single load and an additive load behind two scenes")
    {
        AddLoaded(fixture, "B");
        RunWith(fixture, [](SystemContext& context) {
            context.scene_manager->LoadScene("C");
            context.scene_manager->LoadScene("A", ADDITIVE);
        });
        CHECK(ListOf(fixture.manager) == "A+ B+ C- A-");
        fixture.RunFrame();
        CHECK(ListOf(fixture.manager) == "C+ A+");
    }
    SUBCASE("a closing scene")
    {
        AddLoaded(fixture, "B");
        AddLoaded(fixture, "C");
        Operation operation;
        RunWith(fixture, [&](SystemContext& context) { operation = Unload(context, 1); });
        CHECK(operation != nullptr);
        CHECK(ListOf(fixture.manager) == "A+ B- C+");
        fixture.RunFrame();
        CHECK(ListOf(fixture.manager) == "A+ C+");
    }
    SUBCASE("kept entities are not a scene")
    {
        AddLoaded(fixture, "B");
        RunWith(fixture, [](SystemContext& context) {
            context.scene_manager->DontDestroyOnLoad(*context.scene.FindEntity(TestGuid(A1)));
        });
        CHECK(ListOf(fixture.manager) == "A+ B+");
        fixture.RunFrame();
        CHECK(ListOf(fixture.manager) == "A+ B+");
    }

    CHECK(fixture.manager.GetSceneAt(fixture.manager.GetSceneCount()) == nullptr);
    CHECK(fixture.manager.GetSceneAt(UINT32_MAX) == nullptr);
}

TEST_CASE("scene additive: a failed load leaves the list")
{
    SceneSwitchFixture fixture;
    fixture.AddScene("A", MakeSceneYaml(SCENE_A_ENTITIES, Ambient(AMBIENT_A)));
    fixture.AddScene("B", MakeSceneYaml(SCENE_B_ENTITIES, Ambient(AMBIENT_B)));
    // 一覧にあるが、読めない。
    fixture.AddScene("C", std::nullopt);
    fixture.Start("A");
    SceneLogCapture log;
    uint32_t expected_count = SCENE_A_COUNT;
    std::string expected_list = "A+";

    SUBCASE("LoadScene")
    {
        RunWith(fixture, [](SystemContext& context) { context.scene_manager->LoadScene("C", ADDITIVE); });
        CHECK(ListOf(fixture.manager) == "A+ C-");
        fixture.RunFrame();
        CHECK(EventsOf(fixture.manager).empty());
    }
    SUBCASE("LoadSceneAsync")
    {
        Operation operation;
        RunWith(fixture,
                [&](SystemContext& context) { operation = context.scene_manager->LoadSceneAsync("C", ADDITIVE); });
        REQUIRE(operation != nullptr);
        CHECK(ListOf(fixture.manager) == "A+ C-");
        REQUIRE(RunFramesUntil(fixture, [&]() { return operation->IsFailed(); }));
        CHECK(EventsOf(fixture.manager).empty());
    }
    SUBCASE("a forced LoadSceneAsync")
    {
        Operation operation;
        RunWith(fixture, [&](SystemContext& context) {
            operation = context.scene_manager->LoadSceneAsync("C", ADDITIVE);
            context.scene_manager->LoadScene("B", ADDITIVE);
        });
        REQUIRE(operation != nullptr);
        fixture.RunFrame();
        CHECK(operation->IsFailed());
        CHECK(EventsOf(fixture.manager) == "L:B+");
        expected_count = SCENE_A_COUNT + SCENE_B_COUNT;
        expected_list = "A+ B+";
    }

    CHECK(log.errors.size() == 1);
    CHECK(fixture.scene.GetEntityCount() == expected_count);
    CHECK(ListOf(fixture.manager) == expected_list);
    CHECK(AmbientOf(fixture.scene) == AMBIENT_A);
    CHECK(fixture.manager.GetActiveScene().name == "A");
}

TEST_CASE("scene additive: unload waits behind a held load")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    fixture.Start("A");
    AddLoaded(fixture, "B");

    Operation held;
    Operation unloading;
    RunWith(fixture, [&](SystemContext& context) {
        held = context.scene_manager->LoadSceneAsync("B", ADDITIVE);
        if (held != nullptr)
        {
            held->SetSceneActivationAllowed(false);
        }
        unloading = Unload(context, 1);
    });
    REQUIRE(held != nullptr);
    REQUIRE(unloading != nullptr);
    REQUIRE(RunFramesUntil(fixture, [&]() {
        CHECK(Has(fixture, B1));
        return held->GetProgress() >= READY;
    }));
    for (uint32_t frame = 0; frame < 5; ++frame)
    {
        fixture.RunFrame();
        CHECK(Has(fixture, B1));
        CHECK_FALSE(unloading->IsDone());
    }
    uint32_t expected_count = SCENE_A_COUNT + SCENE_B_COUNT;

    SUBCASE("the load is allowed")
    {
        held->SetSceneActivationAllowed(true);
    }
    SUBCASE("an additive LoadScene ends the wait")
    {
        RunWith(fixture, [](SystemContext& context) { context.scene_manager->LoadScene("A", ADDITIVE); });
        CHECK(Has(fixture, B1));
        expected_count += SCENE_A_COUNT;
    }

    fixture.RunFrame();
    CHECK(held->IsDone());
    CHECK(unloading->IsDone());
    // 2 つ目の B は、先の B があるうちに作るので、GUID が違う。
    CHECK_FALSE(Has(fixture, B1));
    CHECK(Named(fixture.scene, "B1").size() == 1);
    CHECK(fixture.scene.GetEntityCount() == expected_count);
}

TEST_CASE("scene additive: not playing only warns")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    fixture.controller.SetState(PlayState::Stopped);
    fixture.Start("A");
    fixture.RunFrame();

    SceneLogCapture log;
    uint32_t null_count = 0;
    fixture.on_always = [&](SystemContext& context) {
        SceneManager& manager = *context.scene_manager;
        manager.LoadScene("B", ADDITIVE);
        manager.LoadScene(int32_t{1}, ADDITIVE);
        null_count += manager.LoadSceneAsync("B", ADDITIVE) == nullptr ? 1 : 0;
        null_count += manager.LoadSceneAsync(int32_t{1}, ADDITIVE) == nullptr ? 1 : 0;
        null_count += Unload(context, 0) == nullptr ? 1 : 0;
    };
    fixture.RunFrame();
    fixture.on_always = nullptr;
    CHECK(null_count == 3);
    CHECK(log.warnings.size() == 5);
    CHECK(fixture.manager.GetSceneCount() == 1);

    fixture.controller.SetState(PlayState::Playing);
    fixture.RunFrame();
    fixture.RunFrame();
    CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT);
    CHECK(fixture.manager.GetSceneCount() == 1);
    CHECK(log.warnings.size() == 5);
}

TEST_CASE("scene additive: restarting play returns to one scene")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    fixture.Start("A");
    // 同じ B を 2 回足して、2 つ目の GUID を付け直させる。
    AddLoaded(fixture, "B", 2);
    const std::set<std::string> first_guids = GuidsOf(fixture.scene);
    REQUIRE(first_guids.size() == SCENE_A_COUNT + SCENE_B_COUNT * 2);
    Operation waiting;
    RunWith(fixture, [&](SystemContext& context) { waiting = context.scene_manager->LoadSceneAsync("C", ADDITIVE); });
    REQUIRE(waiting != nullptr);
    fixture.controller.SetState(PlayState::Stopped);
    fixture.RunFrame();

    Scene restarted;
    REQUIRE(SDEngine::Scene::LoadSceneYaml(restarted, fixture.texts.at(SceneSwitchFixture::PathOf("A")),
                                           fixture.sources.prefabs, fixture.sources.scripts)
                .has_value());
    fixture.controller.SetState(PlayState::Playing);
    RunFrameOn(fixture, restarted);
    CHECK(fixture.manager.GetSceneCount() == 1);
    CHECK(fixture.manager.GetActiveScene().handle == 0);
    CHECK(fixture.manager.GetActiveScene().name == "A");
    CHECK(restarted.GetEntityCount() == SCENE_A_COUNT);

    fixture.on_stage[SIMULATION] = [](SystemContext& context) {
        context.scene_manager->LoadScene("B", ADDITIVE);
        context.scene_manager->LoadScene("B", ADDITIVE);
    };
    RunFrameOn(fixture, restarted);
    fixture.on_stage[SIMULATION] = nullptr;
    RunFrameOn(fixture, restarted);
    CHECK(GuidsOf(restarted) == first_guids);
}

TEST_CASE("scene additive: one hundred rounds do not grow")
{
    PhysicsAdditiveFixture fixture;
    AddScenes(fixture.test, {}, [](Scene& scene) { AddBody(scene, B1); });
    fixture.test.Start("A");
    // A だけなら B を足し、B を読み終えていれば閉じる。2 フレームで 1 周する。
    fixture.test.on_stage[SIMULATION] = [](SystemContext& context) {
        SceneManager& manager = *context.scene_manager;
        if (manager.GetSceneCount() == 1)
        {
            manager.LoadScene("B", ADDITIVE);
        }
        else if (manager.GetSceneAt(1)->is_loaded)
        {
            static_cast<void>(Unload(context, 1));
        }
    };
    struct Counts
    {
        uint32_t entities = 0;
        uint32_t bodies = 0;
        uint32_t scenes = 0;
        [[nodiscard]] bool operator==(const Counts&) const = default;
    };
    const auto count = [&fixture]() {
        SDEngine::Scene::PhysicsScene* physics = fixture.test.scene.GetPhysicsScene();
        return Counts{.entities = fixture.test.scene.GetEntityCount(),
                      .bodies = physics == nullptr ? 0 : physics->GetWorld().GetBodyCount(),
                      .scenes = fixture.test.manager.GetSceneCount()};
    };

    fixture.test.RunFrame();
    fixture.test.RunFrame();
    const Counts added = count();
    REQUIRE(added.entities == SCENE_A_COUNT + SCENE_B_COUNT);
    REQUIRE(added.bodies == 1);
    fixture.test.RunFrame();
    const Counts closed = count();
    REQUIRE(closed.entities == SCENE_A_COUNT);
    for (uint32_t round = 0; round < 100; ++round)
    {
        CAPTURE(round);
        fixture.test.RunFrame();
        REQUIRE(count() == added);
        fixture.test.RunFrame();
        REQUIRE(count() == closed);
    }
    CHECK(fixture.test.manager.GetSwitchCount() == 0);
}

TEST_CASE("scene additive: a steady frame does not allocate")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    fixture.Start("A");
    AddLoaded(fixture, "B");
    uint32_t loaded_rows = 0;
    fixture.on_stage[SIMULATION] = [&loaded_rows](SystemContext& context) {
        const SceneManager& manager = *context.scene_manager;
        loaded_rows = 0;
        for (uint32_t index = 0; index < manager.GetSceneCount(); ++index)
        {
            loaded_rows += manager.GetSceneAt(index)->is_loaded ? 1 : 0;
        }
    };
    for (uint32_t frame = 0; frame < 10; ++frame)
    {
        fixture.RunFrame();
    }
    REQUIRE(loaded_rows == 2);

    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    for (uint32_t frame = 0; frame < 100; ++frame)
    {
        fixture.RunFrame();
    }
    const uint64_t allocations = SDEngine::Tests::GetThreadAllocationCount() - before;
#if defined(NDEBUG)
    CHECK(allocations == 0);
#else
    // Debug は、標準ライブラリの検査が確保するので、数を出すだけにする。
    INFO("allocations: ", allocations);
    CHECK(loaded_rows == 2);
#endif
}

TEST_CASE("scene additive: a script DLL can add and unload a scene")
{
    REQUIRE(LoadLibraryA("ScriptFixture.dll") != nullptr);
    SceneSwitchFixture fixture(true);
    AddScenes(fixture,
              [](Scene& scene) { scene.FindEntity(TestGuid(A2))->Get<EntityInfo>().name = "FixtureAddScene:B"; });
    fixture.Start("A");

    fixture.RunFrame();
    CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT);
    fixture.RunFrame();
    CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT + SCENE_B_COUNT);
    fixture.RunFrame();
    CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT);
    // 1 回だけ足す。
    fixture.RunFrame();
    fixture.RunFrame();
    CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT);
}
