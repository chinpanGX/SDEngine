#include <algorithm>
#include <new>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "Scene/LocalToWorld.h"
#include "Scene/SceneManagerTestScene.h"
#include "Scene/SceneMembership.h"

// スクリプトが頼んだシーンの切り替えが、次のフレームの先頭で行われる。
namespace
{
    using SDEngine::FRAME_TIMING_COUNT;
    using SDEngine::FrameTiming;
    using SDEngine::Guid;
    using SDEngine::Vector3;
    using SDEngine::Scene::PlayState;
    using SDEngine::Scene::RenderSettings;
    using SDEngine::Scene::SceneEvent;
    using SDEngine::Scene::SceneEventType;
    using SDEngine::Scene::SystemContext;
    using SDEngine::Tests::MakeSceneYaml;
    using SDEngine::Tests::SCENE_A_COUNT;
    using SDEngine::Tests::SCENE_A_ENTITIES;
    using SDEngine::Tests::SCENE_B_COUNT;
    using SDEngine::Tests::SCENE_B_ENTITIES;
    using SDEngine::Tests::SceneLogCapture;
    using SDEngine::Tests::SceneSwitchFixture;
    using SDEngine::Tests::TestGuid;

    constexpr size_t SIMULATION = static_cast<size_t>(FrameTiming::Simulation);
    constexpr size_t INITIALIZATION = static_cast<size_t>(FrameTiming::Initialization);

    // 最初の 1 回だけ call を呼ぶ関数。
    SceneSwitchFixture::Callback Once(std::function<void(SystemContext&)> call)
    {
        return [call = std::move(call), is_done = false](SystemContext& context) mutable {
            if (!is_done)
            {
                is_done = true;
                call(context);
            }
        };
    }

    SceneSwitchFixture::Callback LoadOnce(std::string name)
    {
        return Once([name = std::move(name)](SystemContext& context) { context.scene_manager->LoadScene(name); });
    }

    [[nodiscard]] uint32_t CountContaining(const std::vector<std::string>& messages, std::string_view text)
    {
        return static_cast<uint32_t>(std::ranges::count_if(
            messages, [text](const std::string& message) { return message.find(text) != std::string::npos; }));
    }

    void CheckSceneAIsKept(SceneSwitchFixture& fixture)
    {
        CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT);
        for (const auto& row : SCENE_A_ENTITIES)
        {
            REQUIRE(fixture.scene.FindEntity(TestGuid(row.id)).has_value());
            CHECK(fixture.PositionOf(row.id) == row.position);
        }
        CHECK(fixture.manager.GetSceneEvents().empty());
        CHECK(fixture.manager.GetActiveScene().name == "A");
    }

    // n 行目（1 始まり）を、YAML として読めない行に替える。
    [[nodiscard]] std::string BreakLine(std::string text, uint32_t line)
    {
        size_t begin = 0;
        for (uint32_t index = 1; index < line; ++index)
        {
            begin = text.find('\n', begin) + 1;
        }
        const size_t end = text.find('\n', begin);
        text.replace(begin, end - begin, "  m_Name: [\"unclosed");
        return text;
    }

    // 2 つ目のエンティティの GUID を、1 つ目と同じにする。
    [[nodiscard]] std::string DuplicateFirstGuid(std::string text)
    {
        constexpr std::string_view KEY = "m_EntityGuid: ";
        const size_t first = text.find(KEY) + KEY.size();
        const size_t second = text.find(KEY, first) + KEY.size();
        text.replace(second, text.find('\n', second) - second, text.substr(first, text.find('\n', first) - first));
        return text;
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

TEST_CASE("scene manager: the switch happens at the start of the next frame")
{
    SceneSwitchFixture fixture;
    fixture.AddDefaultScenes();
    fixture.Start("A");
    std::vector<uint32_t> counts;
    for (uint32_t stage = 0; stage < FRAME_TIMING_COUNT; ++stage)
    {
        fixture.on_stage[stage] = [&counts, stage, is_done = false](SystemContext& context) mutable {
            if (stage == 0 && !is_done)
            {
                is_done = true;
                context.scene_manager->LoadScene("B");
            }
            counts.push_back(context.scene.GetEntityCount());
        };
    }

    fixture.RunFrame();
    CHECK(counts.size() >= FRAME_TIMING_COUNT);
    CHECK(std::ranges::all_of(counts, [](uint32_t count) { return count == SCENE_A_COUNT; }));

    counts.clear();
    fixture.RunFrame();
    CHECK(counts.size() >= FRAME_TIMING_COUNT);
    CHECK(std::ranges::all_of(counts, [](uint32_t count) { return count == SCENE_B_COUNT; }));
}

TEST_CASE("scene manager: name, path and index load the same scene")
{
    for (uint32_t way = 0; way < 3; ++way)
    {
        CAPTURE(way);
        SceneSwitchFixture fixture;
        fixture.AddDefaultScenes();
        fixture.Start("A");
        CHECK(fixture.manager.GetActiveScene().name == "A");
        CHECK(fixture.manager.GetActiveScene().path == "Assets/Scenes/A.scene");
        CHECK(fixture.manager.GetActiveScene().build_index == 0);
        fixture.on_stage[SIMULATION] = Once([way](SystemContext& context) {
            if (way == 0)
            {
                context.scene_manager->LoadScene("B");
            }
            else if (way == 1)
            {
                context.scene_manager->LoadScene("assets/scenes/b.scene");
            }
            else
            {
                context.scene_manager->LoadScene(1);
            }
        });
        fixture.RunFrame();
        fixture.RunFrame();
        CHECK(fixture.manager.GetActiveScene().name == "B");
        CHECK(fixture.manager.GetActiveScene().path == "Assets/Scenes/B.scene");
        CHECK(fixture.manager.GetActiveScene().build_index == 1);
        CHECK(fixture.scene.GetEntityCount() == SCENE_B_COUNT);
    }
}

TEST_CASE("scene manager: an entity instantiated after LoadScene goes away")
{
    SceneSwitchFixture fixture;
    fixture.AddDefaultScenes();
    fixture.sources.prefabs = [](std::string_view guid) -> std::optional<std::string> {
        return guid == BOX_GUID ? std::optional<std::string>(std::string(BOX_PREFAB_YAML)) : std::nullopt;
    };
    fixture.Start("A");
    Guid spawned;
    fixture.on_stage[SIMULATION] = Once([&spawned](SystemContext& context) {
        context.scene_manager->LoadScene("B");
        spawned = context.scene.Instantiate(*Guid::Parse(BOX_GUID), Vector3{}, {}, Guid());
    });

    fixture.RunFrame();
    CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT + 1);
    CHECK(fixture.scene.FindEntity(spawned).has_value());

    fixture.RunFrame();
    CHECK(fixture.scene.GetEntityCount() == SCENE_B_COUNT);
    CHECK_FALSE(fixture.scene.FindEntity(spawned).has_value());
}

TEST_CASE("scene manager: two calls in one frame run in order")
{
    SceneSwitchFixture fixture;
    fixture.AddDefaultScenes();
    fixture.Start("A");
    fixture.on_stage[SIMULATION] = Once([](SystemContext& context) {
        context.scene_manager->LoadScene("B");
        context.scene_manager->LoadScene("A");
    });
    std::vector<std::string> seen;
    fixture.on_stage[INITIALIZATION] = [&seen](SystemContext& context) {
        for (const SceneEvent& event : context.scene_manager->GetSceneEvents())
        {
            seen.push_back((event.type == SceneEventType::Unloaded ? "closed " : "loaded ") + event.scene.name);
        }
    };

    fixture.RunFrame();
    CHECK(seen.empty());
    fixture.RunFrame();
    CHECK(seen == std::vector<std::string>{"closed A", "loaded B", "closed B", "loaded A"});
    CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT);
    CHECK(fixture.manager.GetActiveScene().name == "A");
}

TEST_CASE("scene manager: loading the active scene rebuilds it")
{
    SceneSwitchFixture fixture;
    fixture.AddDefaultScenes();
    fixture.Start("A");
    fixture.scene.FindEntity(TestGuid(101))->Get<SDEngine::Scene::Transform>().local_position = {9.0f, 9.0f, 9.0f};
    fixture.scene.DestroyEntity(*fixture.scene.FindEntity(TestGuid(103)));
    fixture.on_stage[SIMULATION] = LoadOnce("A");

    fixture.RunFrame();
    CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT - 1);
    fixture.RunFrame();
    CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT);
    CHECK(fixture.PositionOf(101) == SCENE_A_ENTITIES[0].position);
    CHECK(fixture.manager.GetSceneEvents().size() == 2);
}

TEST_CASE("scene manager: a scene that is not in the list logs one error")
{
    SceneSwitchFixture fixture;
    fixture.AddDefaultScenes();
    fixture.AddScene("Off", MakeSceneYaml(SCENE_B_ENTITIES), false);
    // 一覧に無いが、ファイルはある。
    fixture.texts[SceneSwitchFixture::PathOf("C")] = MakeSceneYaml(SCENE_B_ENTITIES);
    fixture.Start("A");
    SceneLogCapture log;
    fixture.on_stage[SIMULATION] = Once([](SystemContext& context) {
        context.scene_manager->LoadScene("C");
        context.scene_manager->LoadScene(2);
        context.scene_manager->LoadScene(-1);
        context.scene_manager->LoadScene("Off");
    });

    fixture.RunFrame();
    fixture.RunFrame();
    REQUIRE(log.errors.size() == 4);
    CHECK(log.errors[0].find("C") != std::string::npos);
    CHECK(log.errors[1].find("2") != std::string::npos);
    CHECK(log.errors[2].find("-1") != std::string::npos);
    CHECK(log.errors[3].find("Off") != std::string::npos);
    CHECK(CountContaining(log.errors, "EditorBuildSettings.asset") == 4);
    CheckSceneAIsKept(fixture);
}

TEST_CASE("scene manager: a missing or broken file keeps the scene")
{
    const RenderSettings settings{.ambient_intensity = 3.0f};
    SceneSwitchFixture fixture;
    fixture.AddScene("A", MakeSceneYaml(SCENE_A_ENTITIES, settings));
    std::string expected;
    SUBCASE("the text is missing")
    {
        fixture.AddScene("B", std::nullopt);
        expected = "Assets/Scenes/B.scene";
    }
    SUBCASE("line 5 is broken")
    {
        fixture.AddScene("B", BreakLine(MakeSceneYaml(SCENE_B_ENTITIES), 5));
        // 解析のエラーの位置は、壊れた行を含むドキュメントの始まりの行（--- の行）。5 行目は、3 行目から始まる
        // ドキュメントの中にある。
        expected = "（3 行目）";
    }
    SUBCASE("one GUID is used twice")
    {
        fixture.AddScene("B", DuplicateFirstGuid(MakeSceneYaml(SCENE_B_ENTITIES)));
        expected = "Assets/Scenes/B.scene";
    }
    fixture.Start("A");
    SceneLogCapture log;
    fixture.on_stage[SIMULATION] = LoadOnce("B");

    fixture.RunFrame();
    fixture.RunFrame();
    REQUIRE(log.errors.size() == 1);
    CHECK(log.errors[0].find(expected) != std::string::npos);
    CheckSceneAIsKept(fixture);
    CHECK(fixture.scene.GetRenderSettings() == settings);
}

TEST_CASE("scene manager: an exception while loading keeps the scene")
{
    SceneSwitchFixture fixture;
    fixture.AddScene("A", MakeSceneYaml(SCENE_A_ENTITIES));
    fixture.AddScene("B", MakeSceneYaml(SCENE_B_ENTITIES) + std::string(BOX_INSTANCE_YAML));
    bool throws = true;
    fixture.sources.prefabs = [](std::string_view guid) -> std::optional<std::string> {
        return guid == BOX_GUID ? std::optional<std::string>(std::string(BOX_PREFAB_YAML)) : std::nullopt;
    };
    const auto texts = fixture.sources.scenes;
    SceneLogCapture log;

    SUBCASE("the prefab source throws")
    {
        const auto prefabs = fixture.sources.prefabs;
        fixture.sources.prefabs = [&throws, prefabs](std::string_view guid) {
            if (throws)
            {
                throw std::runtime_error("prefab source failed");
            }
            return prefabs(guid);
        };
    }
    SUBCASE("the scene source throws")
    {
        fixture.sources.scenes = [&throws, texts](std::string_view path) {
            if (throws)
            {
                throw std::runtime_error("scene source failed");
            }
            return texts(path);
        };
    }
    SUBCASE("the scene source throws bad_alloc")
    {
        fixture.sources.scenes = [](std::string_view) -> std::optional<std::string> { throw std::bad_alloc(); };
        fixture.Start("A");
        fixture.on_stage[SIMULATION] = LoadOnce("B");
        fixture.RunFrame();
        CHECK_THROWS_AS(fixture.RunFrame(), std::bad_alloc);
        return;
    }
    fixture.Start("A");
    fixture.on_stage[SIMULATION] = LoadOnce("B");

    fixture.RunFrame();
    CHECK_NOTHROW(fixture.RunFrame());
    REQUIRE(log.errors.size() == 1);
    CHECK(log.errors[0].find("Assets/Scenes/B.scene") != std::string::npos);
    CheckSceneAIsKept(fixture);

    throws = false;
    fixture.on_stage[SIMULATION] = LoadOnce("B");
    fixture.RunFrame();
    fixture.RunFrame();
    CHECK(log.errors.size() == 1);
    CHECK(fixture.manager.GetActiveScene().name == "B");
    CHECK(fixture.scene.GetEntityCount() == SCENE_B_COUNT + 1);
}

TEST_CASE("scene manager: LoadScene while not playing only warns")
{
    SceneSwitchFixture fixture;
    fixture.AddDefaultScenes();
    fixture.Start("A");
    fixture.controller.SetState(PlayState::Stopped);
    SceneLogCapture log;
    fixture.on_always = LoadOnce("B");

    fixture.RunFrame();
    CHECK(log.warnings.size() == 1);
    CHECK(log.errors.empty());
    fixture.controller.SetState(PlayState::Playing);
    fixture.RunFrame();
    fixture.RunFrame();
    CheckSceneAIsKept(fixture);
}

TEST_CASE("scene manager: a paused game switches on the next step")
{
    SceneSwitchFixture fixture;
    fixture.AddDefaultScenes();
    fixture.Start("A");
    fixture.on_stage[SIMULATION] = LoadOnce("B");
    fixture.RunFrame();

    fixture.controller.SetState(PlayState::Paused);
    for (uint32_t frame = 0; frame < 3; ++frame)
    {
        fixture.RunFrame();
        CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT);
    }
    fixture.controller.RequestStep();
    fixture.RunFrame();
    CHECK(fixture.scene.GetEntityCount() == SCENE_B_COUNT);
    CHECK(fixture.manager.GetActiveScene().name == "B");
}

TEST_CASE("scene manager: old entities and settings are replaced")
{
    SceneSwitchFixture fixture;
    fixture.AddScene("A", MakeSceneYaml(SCENE_A_ENTITIES, RenderSettings{.ambient_intensity = 3.0f}));
    float expected = 0.0f;
    SUBCASE("the next scene has its own settings")
    {
        fixture.AddScene("B", MakeSceneYaml(SCENE_B_ENTITIES, RenderSettings{.ambient_intensity = 0.5f}));
        expected = 0.5f;
    }
    SUBCASE("the next scene has no settings")
    {
        fixture.AddScene("B", MakeSceneYaml(SCENE_B_ENTITIES));
        expected = 1.0f;
    }
    fixture.Start("A");
    REQUIRE(fixture.scene.GetRenderSettings().ambient_intensity == 3.0f);
    fixture.on_stage[SIMULATION] = LoadOnce("B");

    fixture.RunFrame();
    fixture.RunFrame();
    for (const auto& row : SCENE_A_ENTITIES)
    {
        CHECK_FALSE(fixture.scene.FindEntity(TestGuid(row.id)).has_value());
    }
    CHECK(fixture.scene.GetRenderSettings().ambient_intensity == expected);
    for (const auto& row : SCENE_B_ENTITIES)
    {
        const auto entity = fixture.scene.FindEntity(TestGuid(row.id));
        REQUIRE(entity.has_value());
        REQUIRE(entity->Has<SDEngine::Scene::SceneMembership>());
        CHECK(entity->Read<SDEngine::Scene::SceneMembership>().load_index == 1);
    }
}

TEST_CASE("scene manager: world matrices exist before Initialization")
{
    SceneSwitchFixture fixture;
    fixture.AddDefaultScenes();
    fixture.Start("A");
    fixture.on_stage[SIMULATION] = LoadOnce("B");
    std::optional<Vector3> world;
    fixture.on_stage[INITIALIZATION] = [&world](SystemContext& context) {
        const auto child = context.scene.FindEntity(TestGuid(202));
        if (child.has_value() && !world.has_value() && child->Has<SDEngine::Scene::LocalToWorld>())
        {
            const auto& matrix = child->Read<SDEngine::Scene::LocalToWorld>().matrix;
            world = Vector3{matrix._41, matrix._42, matrix._43};
        }
    };

    fixture.RunFrame();
    fixture.RunFrame();
    REQUIRE(world.has_value());
    CHECK(*world == Vector3{1.0f, 2.0f, 0.0f});
}

TEST_CASE("scene manager: events last one frame")
{
    SceneSwitchFixture fixture;
    fixture.AddDefaultScenes();
    fixture.Start("A");
    fixture.on_stage[SIMULATION] = LoadOnce("B");

    fixture.RunFrame();
    CHECK(fixture.manager.GetSceneEvents().empty());

    fixture.RunFrame();
    const auto events = fixture.manager.GetSceneEvents();
    REQUIRE(events.size() == 2);
    CHECK(events[0].type == SceneEventType::Unloaded);
    CHECK(events[0].scene.name == "A");
    CHECK(events[0].scene.build_index == 0);
    CHECK(events[1].type == SceneEventType::Loaded);
    CHECK(events[1].scene.name == "B");
    CHECK(events[1].scene.path == "Assets/Scenes/B.scene");
    CHECK(fixture.manager.GetSwitchCount() == 1);

    fixture.RunFrame();
    CHECK(fixture.manager.GetSceneEvents().empty());
    CHECK(fixture.manager.GetSwitchCount() == 1);
}
