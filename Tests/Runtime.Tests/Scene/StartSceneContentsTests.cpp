#include <algorithm>
#include <chrono>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "Common/LoopbackServer.h"
#include "EditorLink/EditorSession.h"
#include "EditorLink/Protocol/FrameCodec.h"
#include "EditorLink/SceneSwitchSyncFixture.h"
#include "Scene/SceneManagerTestScene.h"
#include "Scene/VirtualCamera.h"

// エディタの再生で、最初のシーンを読み直すと、再生を始めたときの中身（保存していない変更を含む）になる。
namespace
{
    using SDEngine::FrameTiming;
    using SDEngine::Vector3;
    using SDEngine::Scene::PlayState;
    using SDEngine::Scene::StartSceneContents;
    using SDEngine::Scene::SystemContext;
    using SDEngine::Scene::Transform;
    using SDEngine::Scene::VirtualCamera;
    using SDEngine::Tests::GetThreadAllocationCount;
    using SDEngine::Tests::MakeSceneYaml;
    using SDEngine::Tests::SCENE_A_COUNT;
    using SDEngine::Tests::SCENE_A_ENTITIES;
    using SDEngine::Tests::SCENE_B_COUNT;
    using SDEngine::Tests::SCENE_B_ENTITIES;
    using SDEngine::Tests::SceneLogCapture;
    using SDEngine::Tests::SceneSwitchFixture;
    using SDEngine::Tests::SwitchEntity;
    using SDEngine::Tests::SwitchSyncFixture;
    using SDEngine::Tests::TestGuid;

    constexpr size_t SIMULATION = static_cast<size_t>(FrameTiming::Simulation);
    constexpr uint32_t CUBE = 101;
    constexpr uint32_t UNSAVED = 150;

    SceneSwitchFixture::Callback LoadOnce(std::string name)
    {
        return [name = std::move(name), is_done = false](SystemContext& context) mutable {
            if (!is_done)
            {
                is_done = true;
                context.scene_manager->LoadScene(name);
            }
        };
    }

    void SetX(SDEngine::Scene::Scene& scene, uint32_t id, float x)
    {
        scene.FindEntity(TestGuid(id))->Get<Transform>().local_position.x = x;
    }

    // ファイルの A は x = 1。Scene の A は x = 5 で、ファイルに無いエンティティが 1 つある。
    void StartWithUnsavedChanges(SceneSwitchFixture& fixture)
    {
        fixture.AddDefaultScenes();
        fixture.Start("A");
        SetX(fixture.scene, CUBE, 5.0f);
        REQUIRE(fixture.scene.CreateEntity(TestGuid(UNSAVED)).has_value());
        fixture.manager.SetStartScene(SceneSwitchFixture::PathOf("A"), StartSceneContents::Captured);
    }

    // A の CUBE の x だけを変えた YAML。
    [[nodiscard]] std::string MakeSceneA(float x)
    {
        std::vector<SwitchEntity> rows(SCENE_A_ENTITIES.begin(), SCENE_A_ENTITIES.end());
        rows[0].position.x = x;
        return MakeSceneYaml(rows);
    }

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
}

TEST_CASE("start scene: reloading restores the contents at play start")
{
    SceneSwitchFixture fixture;
    StartWithUnsavedChanges(fixture);
    fixture.on_stage[SIMULATION] = [is_done = false](SystemContext& context) mutable {
        if (!is_done)
        {
            is_done = true;
            // 読み直すときの中身ではなく、再生を始めたときの中身に戻ることを見る。
            SetX(context.scene, CUBE, 9.0f);
            context.scene_manager->LoadScene("A");
        }
    };
    fixture.RunFrame();
    CHECK(fixture.PositionOf(CUBE).x == 9.0f);
    fixture.RunFrame();

    CHECK(fixture.PositionOf(CUBE).x == 5.0f);
    CHECK(fixture.scene.FindEntity(TestGuid(UNSAVED)).has_value());
    CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT + 1);
    CHECK(fixture.manager.HasSwitched(fixture.scene));
}

TEST_CASE("start scene: another scene comes from the file")
{
    SceneSwitchFixture fixture;
    StartWithUnsavedChanges(fixture);
    fixture.on_stage[SIMULATION] = LoadOnce("B");
    fixture.RunFrame();
    fixture.RunFrame();
    CHECK(fixture.scene.GetEntityCount() == SCENE_B_COUNT);
    for (const auto& row : SCENE_B_ENTITIES)
    {
        REQUIRE(fixture.scene.FindEntity(TestGuid(row.id)).has_value());
        CHECK(fixture.PositionOf(row.id) == row.position);
    }

    // 大文字と小文字の違うパスでも、同じシーンとして扱う。
    fixture.on_stage[SIMULATION] = LoadOnce("assets/scenes/a.scene");
    fixture.RunFrame();
    fixture.RunFrame();
    CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT + 1);
    CHECK(fixture.PositionOf(CUBE).x == 5.0f);
}

TEST_CASE("start scene: the default reads the file")
{
    SceneSwitchFixture fixture;
    fixture.AddDefaultScenes();
    fixture.Start("A");
    SetX(fixture.scene, CUBE, 5.0f);
    fixture.on_stage[SIMULATION] = LoadOnce("A");
    fixture.RunFrame();
    fixture.RunFrame();
    CHECK(fixture.PositionOf(CUBE).x == 1.0f);
}

TEST_CASE("start scene: edits before play are included")
{
    SwitchSyncFixture fixture;
    fixture.base.AddDefaultScenes();
    fixture.base.controller.SetState(PlayState::Stopped);
    fixture.StartWith(MakeSceneA(5.0f));

    fixture.SetX(CUBE, 6.0);
    fixture.base.controller.SetState(PlayState::Playing);
    fixture.Frame();
    fixture.SwitchTo("A");
    CHECK(fixture.PositionOf(CUBE).x == 6.0f);
}

TEST_CASE("start scene: each play captures again")
{
    SwitchSyncFixture fixture;
    fixture.base.AddDefaultScenes();
    fixture.StartWith(MakeSceneA(5.0f));
    fixture.Frame();

    fixture.base.controller.SetState(PlayState::Stopped);
    fixture.SendWholeScene(MakeSceneA(5.0f));
    fixture.Frame();
    fixture.Frame();
    fixture.SetX(CUBE, 7.0);
    fixture.base.controller.SetState(PlayState::Playing);
    fixture.Frame();
    fixture.SwitchTo("A");
    CHECK(fixture.PositionOf(CUBE).x == 7.0f);
}

TEST_CASE("start scene: play in the frame of SyncEnd captures the new scene")
{
    SwitchSyncFixture fixture;
    fixture.base.AddDefaultScenes();
    fixture.StartWith(MakeSceneA(5.0f));
    fixture.SwitchTo("B");
    REQUIRE(fixture.Has(201));

    // 停止、全体送り、編集、再生を、1 フレームに受ける。Scene が入れ替わるのは、次のフレーム。
    fixture.base.controller.SetState(PlayState::Stopped);
    fixture.SendWholeScene(MakeSceneA(7.0f));
    fixture.SetX(CUBE, 8.0);
    fixture.base.controller.SetState(PlayState::Playing);
    for (uint32_t frame = 0; frame < 3; ++frame)
    {
        fixture.Frame();
    }
    CHECK_FALSE(fixture.base.manager.HasSwitched(fixture.GetScene()));
    fixture.SwitchTo("A");

    CHECK(fixture.PositionOf(CUBE).x == 8.0f);
    CHECK_FALSE(fixture.Has(201));
    CHECK(fixture.GetScene().GetEntityCount() == SCENE_A_COUNT);
    CHECK(fixture.resync_count == 0);
}

TEST_CASE("start scene: SetPlayScene from the editor captures the contents")
{
    using namespace SDEngine::EditorLink;
    SwitchSyncFixture fixture;
    fixture.base.AddDefaultScenes();
    fixture.base.manager.SetSources(fixture.base.sources);
    fixture.base.controller.SetState(PlayState::Stopped);
    REQUIRE(SDEngine::Scene::LoadSceneYaml(fixture.GetScene(), MakeSceneA(5.0f), {}, {}).has_value());

    SDEngine::Tests::LoopbackServer server;
    auto session = EditorSession::Connect({"127.0.0.1", server.GetPort()});
    REQUIRE(session.has_value());
    REQUIRE(server.Accept());
    (*session)->SetSceneManager(&fixture.base.manager);
    (*session)->SetPlayController(&fixture.base.controller);
    server.Write(
        FrameWriter::Encode(R"({"kind":"cmd","type":"SetPlayScene","body":{"path":"Assets/Scenes/A.scene"}})"));
    server.Write(
        FrameWriter::Encode(R"({"kind":"cmd","type":"SetPlayState","body":{"state":"playing","stepFrame":false}})"));

    // ランタイムの 1 フレームと同じ順で、再生になるまで回す。
    const auto run_frame = [&fixture, &session]() {
        static_cast<void>((*session)->ProcessCommands(fixture.receiver, fixture.frame_index));
        fixture.Frame();
    };
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (fixture.base.controller.GetState() != PlayState::Playing && std::chrono::steady_clock::now() < deadline)
    {
        run_frame();
    }
    REQUIRE(fixture.base.controller.GetState() == PlayState::Playing);
    CHECK(fixture.base.manager.GetActiveScene().path == "Assets/Scenes/A.scene");

    fixture.SwitchTo("A");
    CHECK(fixture.base.manager.HasSwitched(fixture.GetScene()));
    CHECK(fixture.PositionOf(CUBE).x == 5.0f);
    CHECK(fixture.base.manager.GetActiveScene().path == "Assets/Scenes/A.scene");
}

TEST_CASE("start scene: a prefab instance keeps its guids")
{
    SceneSwitchFixture fixture;
    fixture.sources.prefabs = [](std::string_view guid) -> std::optional<std::string> {
        return guid == BOX_GUID ? std::optional<std::string>(std::string(BOX_PREFAB_YAML)) : std::nullopt;
    };
    fixture.AddScene("A", MakeSceneYaml(SCENE_A_ENTITIES) + std::string(BOX_INSTANCE_YAML));
    fixture.Start("A");
    const auto find_box = [&fixture]() {
        std::optional<SDEngine::Guid> guid;
        fixture.scene.ForEach<SDEngine::Scene::EntityInfo>([&guid](SDEngine::Scene::Entity entity) {
            if (entity.Read<SDEngine::Scene::EntityInfo>().name == "Box")
            {
                guid = entity.GetGuid();
            }
        });
        return guid;
    };
    // Prefab の中を指す参照。読み直しで中の GUID が変わると、切れる。
    const std::optional<SDEngine::Guid> box = find_box();
    REQUIRE(box.has_value());
    fixture.scene.FindEntity(TestGuid(CUBE))->Add(VirtualCamera{.tracking_target = SDEngine::EntityRef{*box}});
    fixture.manager.SetStartScene(SceneSwitchFixture::PathOf("A"), StartSceneContents::Captured);
    const auto before = SDEngine::Scene::WriteSceneYaml(fixture.scene);
    REQUIRE(before.has_value());
    REQUIRE(fixture.scene.GetEntityCount() == SCENE_A_COUNT + 1);

    fixture.on_stage[SIMULATION] = LoadOnce("A");
    fixture.RunFrame();
    fixture.RunFrame();
    REQUIRE(fixture.manager.HasSwitched(fixture.scene));

    // 展開した形をもう一度展開すると、GUID が変わるか、エンティティが増える。
    const auto after = SDEngine::Scene::WriteSceneYaml(fixture.scene);
    REQUIRE(after.has_value());
    CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT + 1);
    CHECK(*after == *before);
    CHECK(find_box() == box);
    REQUIRE(fixture.scene.FindEntity(*box).has_value());
    const auto cube = fixture.scene.FindEntity(TestGuid(CUBE));
    REQUIRE(cube.has_value());
    REQUIRE(cube->Has<VirtualCamera>());
    CHECK(cube->Read<VirtualCamera>().tracking_target == SDEngine::EntityRef{*box});
}

TEST_CASE("start scene: a scene outside the list is not captured")
{
    SceneSwitchFixture fixture;
    fixture.AddScene("A", MakeSceneYaml(SCENE_A_ENTITIES), false);
    fixture.controller.SetState(PlayState::Stopped);
    fixture.Start("A");
    fixture.manager.SetStartScene(SceneSwitchFixture::PathOf("A"), StartSceneContents::Captured);
    fixture.RunFrame();
    fixture.RunFrame();

    const uint64_t before_stopped = GetThreadAllocationCount();
    fixture.RunFrame();
    const uint64_t stopped = GetThreadAllocationCount() - before_stopped;

    fixture.controller.SetState(PlayState::Playing);
    const uint64_t before_start = GetThreadAllocationCount();
    fixture.RunFrame();
    const uint64_t start = GetThreadAllocationCount() - before_start;
#ifdef NDEBUG
    CHECK(start == stopped);
#else
    // Debug は、標準ライブラリの検査が確保するので、比べない。
    static_cast<void>(start);
    static_cast<void>(stopped);
#endif
}

namespace
{
    void CheckStoppingCancelsTheSwitch(bool plays_in_the_same_frame)
    {
        SceneLogCapture log;
        SceneSwitchFixture fixture;
        fixture.AddDefaultScenes();
        fixture.Start("A");
        uint32_t event_count = 0;
        fixture.on_always = [&event_count](SystemContext& context) {
            event_count += static_cast<uint32_t>(context.scene_manager->GetSceneEvents().size());
        };
        fixture.on_stage[SIMULATION] = LoadOnce("B");
        fixture.RunFrame();

        fixture.controller.SetState(PlayState::Stopped);
        if (!plays_in_the_same_frame)
        {
            fixture.RunFrame();
            fixture.RunFrame();
            CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT);
        }
        fixture.controller.SetState(PlayState::Playing);
        fixture.RunFrame();
        fixture.RunFrame();

        CHECK(event_count == 0);
        CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT);
        CHECK(fixture.manager.GetActiveScene().name == "A");
        CHECK_FALSE(fixture.manager.HasSwitched(fixture.scene));
        CHECK(log.errors.empty());
    }
}

TEST_CASE("scene switch: stopping in the same frame cancels it")
{
    CheckStoppingCancelsTheSwitch(false);
}

TEST_CASE("scene switch: stop and play in one frame cancels it")
{
    CheckStoppingCancelsTheSwitch(true);
}
