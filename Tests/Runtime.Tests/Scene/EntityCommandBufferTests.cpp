#include <array>
#include <cstdint>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/SceneFile.h"
#include "Common/TestGuid.h"
#include "Core/Guid.h"
#include "Core/TaskScheduler.h"
#include "Scene/EntityInfo.h"
#include "Scene/Hierarchy.h"
#include "Scene/PlayController.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"
#include "Scene/System.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"
#include "Scene/Transform.h"

// システムの Update の中で頼んだ生成と削除が、区切り（FlushEntityCommands）でまとめて行われる。
namespace
{
    using SDEngine::Guid;
    using SDEngine::Quaternion;
    using SDEngine::Vector3;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::EntityInfo;
    using SDEngine::Scene::Parent;
    using SDEngine::Scene::Scene;
    using SDEngine::Scene::SystemContext;
    using SDEngine::Scene::Transform;
    using SDEngine::Tests::TestGuid;

    constexpr std::string_view BOX_GUID = "aaaaaaaaaaaaaaaabbbbbbbbbbbbbbbb";
    constexpr std::string_view HEADER = "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n";

    // 根の Box（拡大 2）と、子の Lid（y = 1）。
    constexpr std::string_view BOX_PREFAB_YAML = "--- !u!1 &100\n"
                                                 "GameObject:\n"
                                                 "  serializedVersion: 1\n"
                                                 "  m_EntityGuid: 00000000000000010000000000000064\n"
                                                 "  m_Name: \"Box\"\n"
                                                 "  m_IsActive: 1\n"
                                                 "  m_TagString: \"Crate\"\n"
                                                 "  m_Layer: 3\n"
                                                 "  m_StaticEditorFlags: 0\n"
                                                 "  m_Component:\n"
                                                 "  - component: {fileID: 500}\n"
                                                 "--- !u!4 &500\n"
                                                 "Transform:\n"
                                                 "  serializedVersion: 1\n"
                                                 "  m_GameObject: {fileID: 100}\n"
                                                 "  m_LocalPosition: {x: 0, y: 0, z: 0}\n"
                                                 "  m_LocalRotation: {x: 0, y: 0, z: 0, w: 1}\n"
                                                 "  m_LocalScale: {x: 2, y: 2, z: 2}\n"
                                                 "  m_Children:\n"
                                                 "  - {fileID: 501}\n"
                                                 "  m_Father: {fileID: 0}\n"
                                                 "--- !u!1 &200\n"
                                                 "GameObject:\n"
                                                 "  serializedVersion: 1\n"
                                                 "  m_EntityGuid: 000000000000000100000000000000c8\n"
                                                 "  m_Name: \"Lid\"\n"
                                                 "  m_IsActive: 1\n"
                                                 "  m_TagString: \"Untagged\"\n"
                                                 "  m_Layer: 0\n"
                                                 "  m_StaticEditorFlags: 0\n"
                                                 "  m_Component:\n"
                                                 "  - component: {fileID: 501}\n"
                                                 "--- !u!4 &501\n"
                                                 "Transform:\n"
                                                 "  serializedVersion: 1\n"
                                                 "  m_GameObject: {fileID: 200}\n"
                                                 "  m_LocalPosition: {x: 0, y: 1, z: 0}\n"
                                                 "  m_LocalRotation: {x: 0, y: 0, z: 0, w: 1}\n"
                                                 "  m_LocalScale: {x: 1, y: 1, z: 1}\n"
                                                 "  m_Father: {fileID: 500}\n";

    // Box を上書き無しで根に置いたシーン（読み込みで展開する側）。
    constexpr std::string_view BOX_INSTANCE_YAML =
        "--- !u!1001 &1001\n"
        "PrefabInstance:\n"
        "  serializedVersion: 2\n"
        "  m_Modification:\n"
        "    serializedVersion: 3\n"
        "    m_TransformParent: {fileID: 0}\n"
        "    m_Modifications: []\n"
        "    m_RemovedComponents: []\n"
        "    m_RemovedGameObjects: []\n"
        "    m_AddedGameObjects: []\n"
        "    m_AddedComponents: []\n"
        "  m_SourcePrefab: {fileID: 100100000, guid: aaaaaaaaaaaaaaaabbbbbbbbbbbbbbbb, type: 3}\n";

    SDEngine::Asset::PrefabTextSource BoxSource()
    {
        return [](std::string_view guid) -> std::optional<std::string> {
            if (guid != BOX_GUID)
            {
                return std::nullopt;
            }
            return std::string(HEADER) + std::string(BOX_PREFAB_YAML);
        };
    }

    Guid BoxGuid()
    {
        return *Guid::Parse(BOX_GUID);
    }

    // テストが渡した関数を、Update の中で呼ぶだけのシステム。
    class CallbackSystem final : public SDEngine::Scene::ISystem
    {
      public:
        explicit CallbackSystem(std::function<void(SystemContext&)>& callback) : callback(callback)
        {
        }

        void Update(SystemContext& context) override
        {
            if (this->callback)
            {
                this->callback(context);
            }
        }

      private:
        std::function<void(SystemContext&)>& callback;
    };

    // ランタイムと同じ SystemRunner で 1 フレーム回す。区切りは、テストが別に呼ぶ（そのフレームの間は
    // 変わらないことを見るため）。
    struct CommandFixture
    {
        CommandFixture()
        {
            std::array<SDEngine::Scene::SystemDesc, 1> table;
            table[0].name = "EntityCommandTestSystem";
            table[0].factory = [this]() { return std::make_unique<CallbackSystem>(this->on_update); };
            const auto schedule = SDEngine::Scene::BuildSchedule(table);
            REQUIRE(schedule.has_value());
            this->runner.emplace(*schedule);
            this->controller.SetState(SDEngine::Scene::PlayState::Playing);
        }

        void RunFrame(std::function<void(SystemContext&)> update)
        {
            this->on_update = std::move(update);
            this->scheduler.BeginFrame();
            this->runner->Run(this->scene, this->controller.BeginFrame(), 0.016f);
            this->on_update = nullptr;
        }

        void Flush()
        {
            this->scene.FlushEntityCommands(BoxSource());
        }

        SDEngine::TaskScheduler scheduler;
        std::function<void(SystemContext&)> on_update;
        std::optional<SDEngine::Scene::SystemRunner> runner;
        Scene scene;
        SDEngine::Scene::PlayController controller;
    };

    std::optional<Entity> FindByName(Scene& scene, std::string_view name)
    {
        std::optional<Entity> found;
        scene.ForEach<EntityInfo>([&](Entity entity) {
            if (entity.Read<EntityInfo>().name == name)
            {
                found = entity;
            }
        });
        return found;
    }

    // エンティティの値を、GUID を含まない文にして並べる（GUID は、インスタンスごとに違うため）。
    std::vector<std::string> DescribeEntities(Scene& scene)
    {
        std::vector<std::string> lines;
        scene.ForEach<EntityInfo>([&](Entity entity) {
            const EntityInfo& info = entity.Read<EntityInfo>();
            const Transform& transform = entity.Read<Transform>();
            std::string parent_name = "(root)";
            if (entity.Has<Parent>())
            {
                parent_name = scene.FindEntity(entity.Read<Parent>().parent)->Read<EntityInfo>().name;
            }
            lines.push_back(std::format(
                "{} active={} tag={} layer={} static={} pos=({},{},{}) rot=({},{},{},{}) scale=({},{},{}) parent={}",
                info.name, info.is_active, info.tag_string, info.layer, info.static_editor_flags,
                transform.local_position.x, transform.local_position.y, transform.local_position.z,
                transform.local_rotation.x, transform.local_rotation.y, transform.local_rotation.z,
                transform.local_rotation.w, transform.local_scale.x, transform.local_scale.y, transform.local_scale.z,
                parent_name));
        });
        return lines;
    }
}

TEST_CASE("EntityCommandBuffer: Instantiate in a system Update creates the prefab entities after the flush")
{
    CommandFixture fixture;
    const Guid ground_guid = TestGuid(1);
    fixture.scene.CreateEntity(ground_guid)->Add(Transform{});

    const Vector3 position{1.0f, 2.0f, 3.0f};
    const Quaternion rotation{0.0f, 1.0f, 0.0f, 0.0f};
    Guid spawned;
    uint32_t count_in_update = 0;
    fixture.RunFrame([&](SystemContext& context) {
        spawned = context.scene.Instantiate(BoxGuid(), position, rotation, ground_guid);
        count_in_update = context.scene.GetEntityCount();
    });

    // そのフレームの間は、数が変わらない。ID は、すぐに返る。
    CHECK(spawned != Guid());
    CHECK(count_in_update == 1);
    CHECK(fixture.scene.GetEntityCount() == 1);
    CHECK_FALSE(fixture.scene.FindEntity(spawned).has_value());

    fixture.Flush();

    REQUIRE(fixture.scene.GetEntityCount() == 3);
    const std::optional<Entity> box = fixture.scene.FindEntity(spawned);
    REQUIRE(box.has_value());
    CHECK(box->Read<EntityInfo>().name == "Box");
    CHECK(box->Read<EntityInfo>().tag_string == "Crate");
    CHECK(box->Read<Transform>().local_position == position);
    CHECK(box->Read<Transform>().local_rotation == rotation);
    CHECK(box->Read<Transform>().local_scale == Vector3{2.0f, 2.0f, 2.0f});
    REQUIRE(box->Has<Parent>());
    CHECK(box->Read<Parent>().parent == ground_guid);

    const std::optional<Entity> lid = FindByName(fixture.scene, "Lid");
    REQUIRE(lid.has_value());
    CHECK(lid->Read<Transform>().local_position == Vector3{0.0f, 1.0f, 0.0f});
    REQUIRE(lid->Has<Parent>());
    CHECK(lid->Read<Parent>().parent == spawned);

    // 区切りを空でもう一度呼んでも、増えない。
    fixture.Flush();
    CHECK(fixture.scene.GetEntityCount() == 3);
}

TEST_CASE("EntityCommandBuffer: two Instantiate calls of one prefab make separate entities")
{
    CommandFixture fixture;
    Guid first;
    Guid second;
    fixture.RunFrame([&](SystemContext& context) {
        first = context.scene.Instantiate(BoxGuid(), Vector3{}, Quaternion{}, Guid());
        second = context.scene.Instantiate(BoxGuid(), Vector3{5.0f, 0.0f, 0.0f}, Quaternion{}, Guid());
    });
    fixture.Flush();

    CHECK(first != second);
    CHECK(fixture.scene.GetEntityCount() == 4);
    REQUIRE(fixture.scene.FindEntity(first).has_value());
    REQUIRE(fixture.scene.FindEntity(second).has_value());
    CHECK_FALSE(fixture.scene.FindEntity(first)->Has<Parent>());
    CHECK(fixture.scene.FindEntity(second)->Read<Transform>().local_position == Vector3{5.0f, 0.0f, 0.0f});
}

TEST_CASE("EntityCommandBuffer: Destroy removes the entity and its descendants after the flush")
{
    CommandFixture fixture;
    const Guid ground_guid = TestGuid(1);
    fixture.scene.CreateEntity(ground_guid)->Add(Transform{});
    Guid spawned;
    fixture.RunFrame(
        [&](SystemContext& context) { spawned = context.scene.Instantiate(BoxGuid(), {}, {}, ground_guid); });
    fixture.Flush();
    REQUIRE(fixture.scene.GetEntityCount() == 3);

    uint32_t count_in_update = 0;
    fixture.RunFrame([&](SystemContext& context) {
        context.scene.Destroy(spawned);
        count_in_update = context.scene.GetEntityCount();
    });
    CHECK(count_in_update == 3);
    CHECK(fixture.scene.GetEntityCount() == 3);

    fixture.Flush();
    CHECK(fixture.scene.GetEntityCount() == 1);
    CHECK_FALSE(fixture.scene.FindEntity(spawned).has_value());
    CHECK_FALSE(FindByName(fixture.scene, "Lid").has_value());
    CHECK(fixture.scene.FindEntity(ground_guid).has_value());
}

TEST_CASE("EntityCommandBuffer: Destroy of an entity instantiated in the same frame leaves nothing")
{
    CommandFixture fixture;
    const Guid ground_guid = TestGuid(1);
    fixture.scene.CreateEntity(ground_guid)->Add(Transform{});
    Guid spawned;
    fixture.RunFrame([&](SystemContext& context) {
        spawned = context.scene.Instantiate(BoxGuid(), {}, {}, ground_guid);
        context.scene.Destroy(spawned);
        // 同じものを 2 回消すのも、無いものを消すのも、エラーにしない。
        context.scene.Destroy(spawned);
        context.scene.Destroy(TestGuid(99));
    });
    CHECK(fixture.scene.GetEntityCount() == 1);

    fixture.Flush();
    CHECK(fixture.scene.GetEntityCount() == 1);
    CHECK_FALSE(fixture.scene.FindEntity(spawned).has_value());
    CHECK_FALSE(FindByName(fixture.scene, "Box").has_value());
    CHECK_FALSE(FindByName(fixture.scene, "Lid").has_value());
    CHECK_FALSE(fixture.scene.FindEntity(ground_guid)->Has<SDEngine::Scene::Children>());
}

TEST_CASE("EntityCommandBuffer: instantiated values match the same prefab expanded by the scene load")
{
    Scene loaded;
    const std::string scene_text = std::string(HEADER) + std::string(BOX_INSTANCE_YAML);
    REQUIRE(SDEngine::Scene::LoadSceneYaml(loaded, scene_text, BoxSource()).has_value());

    CommandFixture fixture;
    // 読み込みの側は上書きが無いので、位置と回転は Prefab の根と同じ値を渡す。
    fixture.RunFrame(
        [&](SystemContext& context) { (void)context.scene.Instantiate(BoxGuid(), Vector3{}, Quaternion{}, Guid()); });
    fixture.Flush();

    const std::vector<std::string> expected = DescribeEntities(loaded);
    REQUIRE(expected.size() == 2);
    CHECK(DescribeEntities(fixture.scene) == expected);
}
