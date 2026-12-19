// テストのマクロは、テスト用のアセンブリだけで使える。
#define SDENGINE_TEST_ASSEMBLY
#include "Scene/ScriptTest.h"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <Windows.h>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/TestFiles.h"
#include "Core/Guid.h"
#include "Core/Reflection/FieldJson.h"
#include "Core/Reflection/ValueTypes.h"
#include "Runtime/ExitCodes.h"
#include "Runtime/ScriptTestRunner.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/Entity.h"
#include "Scene/EntityInfo.h"
#include "Scene/Scene.h"
#include "Scene/SceneWriter.h"
#include "Scene/Transform.h"

// 登録表はプロセスに 1 つなので、わざと失敗させるテストも表に残る。
// どのケースも絞り込みを付けて、自分のテストだけを実行する。
namespace
{
    constexpr std::string_view HEADER_GUID = "0123456789abcdef0123456789abcdef";
    constexpr std::string_view BOX_GUID = "aaaaaaaaaaaaaaaabbbbbbbbbbbbbbbb";
    const SDEngine::Guid ENTITY_GUID = *SDEngine::Guid::Parse("00000000000000000000000000000001");
    const SDEngine::Vector3 LEFT_VECTOR{1.0f, 2.0f, 3.0f};
    const SDEngine::Vector3 RIGHT_VECTOR{1.0f, 2.0f, 4.0f};

    // 型の登録が無い列挙型。値は整数で出る。
    enum class Unregistered : int32_t
    {
    };

    uint32_t failing_line = 0;
    bool reached_after_failure = false;
    uint32_t alpha_calls = 0;
    uint32_t beta_calls = 0;
    int32_t once_count = 0;
    bool scenes_are_different = false;
    uint32_t first_scene_entities = 0;
    uint32_t second_scene_entities = 0;
    nlohmann::json loaded_fixture;
    bool loaded_box = false;
    bool loaded_missing_prefab = false;
    bool reached_after_missing_scene = false;
    bool reached_after_broken_scene = false;

    SDENGINE_TEST(Basic_Pass)
    {
        SDENGINE_CHECK(1 + 1 == 2);
    }

    SDENGINE_TEST(Basic_Fail)
    {
        failing_line = __LINE__ + 1;
        SDENGINE_CHECK(1 + 1 == 3);
        reached_after_failure = true;
    }

    SDENGINE_TEST(Filter_Alpha)
    {
        ++alpha_calls;
    }

    SDENGINE_TEST(Filter_Beta)
    {
        ++beta_calls;
    }

    SDENGINE_TEST(Order_Z)
    {
    }

    SDENGINE_TEST(Order_A)
    {
    }

    SDENGINE_TEST(Eq_Values)
    {
        SDENGINE_CHECK_EQ(3, 4);
        SDENGINE_CHECK_EQ(std::string("ab"), "cd");
        SDENGINE_CHECK_EQ(LEFT_VECTOR, RIGHT_VECTOR);
        SDENGINE_CHECK_EQ(Unregistered{5}, Unregistered{6});
        SDENGINE_CHECK_EQ(7, 7);
    }

    SDENGINE_TEST(Near_Values)
    {
        SDENGINE_CHECK_NEAR(1.5, 2.0, 0.5);
        SDENGINE_CHECK_NEAR(1.5, 2.0, 0.25);
        SDENGINE_CHECK_NEAR(2.0, 1.5, 0.25);
        SDENGINE_CHECK_NEAR(std::numeric_limits<double>::quiet_NaN(), 2.0, 0.5);
    }

    SDENGINE_TEST(Once_Increment)
    {
        SDENGINE_CHECK_EQ(++once_count, 5);
    }

    SDENGINE_TEST(Scene_Create)
    {
        SDEngine::Scene::Scene& first = ctx.CreateScene();
        SDENGINE_CHECK(first.CreateEntity(ENTITY_GUID).has_value());
        SDEngine::Scene::Scene& second = ctx.CreateScene();
        scenes_are_different = &first != &second;
        first_scene_entities = first.GetEntityCount();
        second_scene_entities = second.GetEntityCount();
    }

    // スクリプトの型（DLL の中にある FixtureComponent）の操作。型は、名前でだけ扱う。
    const SDEngine::Scene::ComponentOps& FixtureOps()
    {
        static const HMODULE module = LoadLibraryA("ScriptFixture.dll");
        REQUIRE(module != nullptr);
        const auto found = SDEngine::Scene::ComponentRegistry::Get().Find("FixtureComponent");
        REQUIRE(found.has_value());
        return found->get();
    }

    SDENGINE_TEST(Load_Main)
    {
        SDEngine::Scene::Scene& scene = ctx.LoadScene("Assets/Main.scene");
        if (const auto entity = scene.FindEntity(ENTITY_GUID); entity && FixtureOps().Has(*entity))
        {
            loaded_fixture = FixtureOps().ToJson(*entity);
        }
        scene.ForEach<SDEngine::Scene::EntityInfo>([](SDEngine::Scene::Entity entity) {
            const std::string& name = entity.Get<SDEngine::Scene::EntityInfo>().name;
            loaded_box = loaded_box || name == "Box";
            loaded_missing_prefab = loaded_missing_prefab || name.find("Missing Prefab") != std::string::npos;
        });
    }

    SDENGINE_TEST(Abort_A)
    {
        [[maybe_unused]] SDEngine::Scene::Scene& scene = ctx.LoadScene("Assets/Missing.scene");
        reached_after_missing_scene = true;
    }

    SDENGINE_TEST(Abort_B)
    {
        [[maybe_unused]] SDEngine::Scene::Scene& scene = ctx.LoadScene("Assets/Broken.scene");
        reached_after_broken_scene = true;
    }

    SDENGINE_TEST(Abort_C)
    {
    }

    constexpr uint32_t THROW_A_LINE = __LINE__ + 1;
    SDENGINE_TEST(Throw_A)
    {
        throw std::runtime_error("わざと投げた");
    }

    constexpr uint32_t THROW_B_LINE = __LINE__ + 1;
    SDENGINE_TEST(Throw_B)
    {
        throw 7;
    }

    SDENGINE_TEST(Throw_C)
    {
    }

    // 一時フォルダに作る、テスト用のプロジェクト。終わるときに消す。
    struct TemporaryProject
    {
        std::filesystem::path root = SDEngine::Tests::MakeTemporaryDirectory();

        ~TemporaryProject()
        {
            std::error_code error;
            std::filesystem::remove_all(this->root, error);
        }

        void Write(std::string_view path, std::string_view text) const
        {
            const std::filesystem::path file = this->root / path;
            std::filesystem::create_directories(file.parent_path());
            std::ofstream(file, std::ios::binary) << text;
        }

        void WriteMeta(std::string_view path, std::string_view guid) const
        {
            this->Write(path,
                        std::format("fileFormatVersion: 2\nguid: {}\nDefaultImporter:\n  userData: \"\"\n", guid));
        }
    };

    std::vector<SDEngine::ScriptTestResult> Run(const TemporaryProject& project, std::string filter)
    {
        const auto results = SDEngine::RunScriptTests({.project_directory = project.root, .filter = std::move(filter)});
        REQUIRE(results.has_value());
        return *results;
    }

    bool Contains(const std::string& text, std::string_view part)
    {
        return text.find(part) != std::string::npos;
    }

    // FixtureComponent を .h の GUID で指すエンティティ 1 つと、Box.prefab のインスタンス 1 つのシーン。
    std::string MainSceneText()
    {
        constexpr std::string_view TYPE_NAME_LINE = "  m_TypeName: \"FixtureComponent\"\n";
        SDEngine::Scene::Scene scene;
        const auto entity = scene.CreateEntity(ENTITY_GUID);
        REQUIRE(entity.has_value());
        entity->Add(SDEngine::Scene::EntityInfo{.name = "scripted"});
        entity->Add(SDEngine::Scene::Transform{});
        REQUIRE(
            FixtureOps().AddFromJson(*entity, {{"speed", 4.25f}, {"count", 9}, {"label", "from file"}}).has_value());

        auto text = SDEngine::Scene::WriteSceneYaml(scene);
        REQUIRE(text.has_value());
        const size_t position = text->find(TYPE_NAME_LINE);
        REQUIRE(position != std::string::npos);
        text->replace(position, TYPE_NAME_LINE.size(),
                      std::format("  m_Script: {{fileID: 11500000, guid: {}, type: 3}}\n", HEADER_GUID));
        *text += std::format("--- !u!1001 &1001\n"
                             "PrefabInstance:\n"
                             "  serializedVersion: 2\n"
                             "  m_Modification:\n"
                             "    serializedVersion: 3\n"
                             "    m_TransformParent: {{fileID: 0}}\n"
                             "    m_Modifications: []\n"
                             "    m_RemovedComponents: []\n"
                             "    m_RemovedGameObjects: []\n"
                             "    m_AddedGameObjects: []\n"
                             "    m_AddedComponents: []\n"
                             "  m_SourcePrefab: {{fileID: 100100000, guid: {}, type: 3}}\n",
                             BOX_GUID);
        return *text;
    }

    constexpr std::string_view BOX_PREFAB_TEXT = "%YAML 1.1\n"
                                                 "%TAG !u! tag:unity3d.com,2011:\n"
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
}

TEST_CASE("ScriptTest: a failed check is recorded and the test goes on")
{
    const TemporaryProject project;
    reached_after_failure = false;

    const auto results = Run(project, R"(^Runtime\.Tests\.Basic_)");

    REQUIRE(results.size() == 2);
    CHECK(results[0].assembly == "Runtime.Tests");
    CHECK(results[0].name == "Basic_Fail");
    CHECK_FALSE(results[0].passed);
    REQUIRE(results[0].failures.size() == 1);
    CHECK(results[0].failures[0].line == failing_line);
    CHECK(results[0].failures[0].file.ends_with("ScriptTestTests.cpp"));
    CHECK(results[0].failures[0].message == "1 + 1 == 3");
    CHECK(reached_after_failure);
    CHECK(results[1].name == "Basic_Pass");
    CHECK(results[1].passed);
    CHECK(results[1].failures.empty());
}

TEST_CASE("ScriptTest: only the tests that match the filter run")
{
    const TemporaryProject project;
    alpha_calls = 0;
    beta_calls = 0;

    const auto partial = Run(project, "Filter_Al");
    REQUIRE(partial.size() == 1);
    CHECK(partial[0].name == "Filter_Alpha");
    CHECK(alpha_calls == 1);
    CHECK(beta_calls == 0);

    // 当てる相手は <アセンブリ>.<テスト>。テストの名前の頭には合わない。
    CHECK(Run(project, "^Filter_").empty());
    CHECK(alpha_calls == 1);

    const auto both = Run(project, R"(^Runtime\.Tests\.Filter_)");
    CHECK(both.size() == 2);
    CHECK(alpha_calls == 2);
    CHECK(beta_calls == 1);
}

TEST_CASE("ScriptTest: tests run in the order of assembly and name")
{
    const TemporaryProject project;
    REQUIRE(LoadLibraryA("ScriptFixture.dll") != nullptr);

    const auto results = Run(project, R"(\.Order_)");

    std::vector<std::string> names;
    for (const SDEngine::ScriptTestResult& result : results)
    {
        names.push_back(result.assembly + "." + result.name);
    }
    CHECK(names == std::vector<std::string>{"Runtime.Tests.Order_A", "Runtime.Tests.Order_Z", "ScriptFixture.Order_A",
                                            "ScriptFixture.Order_B"});
}

TEST_CASE("ScriptTest: CHECK_EQ puts both values in the message")
{
    const TemporaryProject project;

    const auto results = Run(project, R"(^Runtime\.Tests\.Eq_Values$)");

    REQUIRE(results.size() == 1);
    const std::vector<SDEngine::Testing::TestFailure>& failures = results[0].failures;
    REQUIRE(failures.size() == 4);
    CHECK(failures[0].message == "3 == 4（左 3、右 4）");
    CHECK(Contains(failures[1].message, "（左 ab、右 cd）"));
    CHECK(Contains(failures[2].message, std::format("（左 {}、右 {}）", SDEngine::FieldToJson(LEFT_VECTOR).dump(),
                                                    SDEngine::FieldToJson(RIGHT_VECTOR).dump())));
    CHECK(Contains(failures[3].message, "（左 5、右 6）"));
}

TEST_CASE("ScriptTest: CHECK_NEAR uses the tolerance")
{
    const TemporaryProject project;

    const auto results = Run(project, R"(^Runtime\.Tests\.Near_Values$)");

    REQUIRE(results.size() == 1);
    const std::vector<SDEngine::Testing::TestFailure>& failures = results[0].failures;
    REQUIRE(failures.size() == 3);
    CHECK(failures[0].message == "1.5 ≒ 2.0（左 1.5、右 2、許容値 0.25）");
    CHECK(failures[1].line == failures[0].line + 1);
    CHECK(failures[2].line == failures[0].line + 2);
}

TEST_CASE("ScriptTest: the arguments of a check are evaluated once")
{
    const TemporaryProject project;
    once_count = 0;

    const auto results = Run(project, R"(^Runtime\.Tests\.Once_Increment$)");

    REQUIRE(results.size() == 1);
    REQUIRE(results[0].failures.size() == 1);
    CHECK(Contains(results[0].failures[0].message, "（左 1、右 5）"));
    CHECK(once_count == 1);
}

TEST_CASE("ScriptTest: CreateScene returns a new empty scene")
{
    const TemporaryProject project;
    scenes_are_different = false;

    const auto results = Run(project, R"(^Runtime\.Tests\.Scene_Create$)");

    REQUIRE(results.size() == 1);
    CHECK(results[0].passed);
    CHECK(scenes_are_different);
    CHECK(first_scene_entities == 1);
    CHECK(second_scene_entities == 0);
}

TEST_CASE("ScriptTest: LoadScene reads script components and prefabs")
{
    const TemporaryProject project;
    project.Write("Assets/Main.scene", MainSceneText());
    project.Write("Assets/Scripts/FixtureComponent.h", "struct FixtureComponent {};\n");
    project.WriteMeta("Assets/Scripts/FixtureComponent.h.meta", HEADER_GUID);
    project.Write("Assets/Box.prefab", BOX_PREFAB_TEXT);
    project.WriteMeta("Assets/Box.prefab.meta", BOX_GUID);
    loaded_fixture = nullptr;
    loaded_box = false;
    loaded_missing_prefab = false;

    const auto results = Run(project, R"(^Runtime\.Tests\.Load_Main$)");

    REQUIRE(results.size() == 1);
    INFO((results[0].failures.empty() ? std::string() : results[0].failures[0].message));
    CHECK(results[0].passed);
    REQUIRE(loaded_fixture.is_object());
    CHECK(loaded_fixture["speed"] == 4.25f);
    CHECK(loaded_fixture["count"] == 9);
    CHECK(loaded_box);
    CHECK_FALSE(loaded_missing_prefab);
}

TEST_CASE("ScriptTest: LoadScene stops the test when the scene cannot be read")
{
    const TemporaryProject project;
    project.Write("Assets/Broken.scene", "%YAML 1.1\n[broken\n");
    reached_after_missing_scene = false;
    reached_after_broken_scene = false;

    const auto results = Run(project, R"(^Runtime\.Tests\.Abort_)");

    REQUIRE(results.size() == 3);
    CHECK_FALSE(results[0].passed);
    CHECK_FALSE(results[1].passed);
    CHECK(results[2].passed);
    const std::string_view paths[] = {"Assets/Missing.scene", "Assets/Broken.scene"};
    const uint32_t lines[] = {0, 2};
    for (size_t index = 0; index < 2; ++index)
    {
        CAPTURE(index);
        REQUIRE(results[index].failures.size() == 1);
        const SDEngine::Testing::TestFailure& failure = results[index].failures[0];
        const std::string prefix = std::format("シーンを読めない: {}: ", paths[index]);
        CHECK(failure.message.starts_with(prefix));
        CHECK(failure.message.size() > prefix.size());
        CHECK(failure.file == paths[index]);
        CHECK(failure.line == lines[index]);
    }
    CHECK(results[0].failures[0].message == "シーンを読めない: Assets/Missing.scene: ファイルを開けない");
    // 読み込みの失敗の文に、呼ぶ側がもう一度パスを足していない。
    const std::string& broken_message = results[1].failures[0].message;
    const size_t first_path = broken_message.find(paths[1]);
    CHECK(first_path != std::string::npos);
    CHECK(broken_message.find(paths[1], first_path + 1) == std::string::npos);
    CHECK_FALSE(reached_after_missing_scene);
    CHECK_FALSE(reached_after_broken_scene);
}

TEST_CASE("ScriptTest: an exception fails the test and the next test runs")
{
    const TemporaryProject project;

    const auto results = Run(project, R"(^Runtime\.Tests\.Throw_)");

    REQUIRE(results.size() == 3);
    CHECK_FALSE(results[0].passed);
    CHECK_FALSE(results[1].passed);
    CHECK(results[2].passed);
    const uint32_t lines[] = {THROW_A_LINE, THROW_B_LINE};
    for (size_t index = 0; index < 2; ++index)
    {
        CAPTURE(index);
        REQUIRE(results[index].failures.size() == 1);
        CHECK(results[index].failures[0].line == lines[index]);
        CHECK(results[index].failures[0].file.ends_with("ScriptTestTests.cpp"));
        CHECK_FALSE(results[index].failures[0].message.empty());
    }
    CHECK(Contains(results[0].failures[0].message, "わざと投げた"));
}

TEST_CASE("ScriptTest: the result file and the exit code")
{
    const TemporaryProject project;
    const std::filesystem::path results_path = project.root / "results.json";
    const auto run = [&](std::string filter, const std::filesystem::path& path) {
        return SDEngine::RunScriptTestsToFile({.project_directory = project.root, .filter = std::move(filter)}, path);
    };
    const auto read = [&] { return nlohmann::json::parse(SDEngine::Tests::ReadAllBytes(results_path)); };

    CHECK(run(R"(^Runtime\.Tests\.Basic_Pass$)", results_path) == SDEngine::ExitCode::PASS);
    nlohmann::json document = read();
    CHECK(document["mode"] == "edit");
    CHECK(document["tests"].size() == 1);

    CHECK(run(R"(^Runtime\.Tests\.Basic_)", results_path) == SDEngine::ExitCode::FAIL);
    document = read();
    CHECK(document["mode"] == "edit");
    REQUIRE(document["tests"].size() == 2);
    for (const nlohmann::json& test : document["tests"])
    {
        CHECK(test["assembly"] == "Runtime.Tests");
        CHECK(test["name"].is_string());
        CHECK(test["passed"].is_boolean());
        CHECK(test["failures"].is_array());
    }
    CHECK(document["tests"][0]["passed"] == false);
    REQUIRE(document["tests"][0]["failures"].size() == 1);
    const nlohmann::json& failure = document["tests"][0]["failures"][0];
    CHECK(failure["file"].is_string());
    CHECK(failure["line"].is_number_unsigned());
    CHECK(failure["line"] == failing_line);
    CHECK(failure["message"] == "1 + 1 == 3");

    CHECK(run("NoSuchTest", results_path) == SDEngine::ExitCode::PASS);
    document = read();
    CHECK(document["tests"].is_array());
    CHECK(document["tests"].empty());

    const std::filesystem::path missing = project.root / "missing";
    CHECK(run(R"(^Runtime\.Tests\.Basic_Pass$)", missing / "results.json") == SDEngine::ExitCode::BAD_ARGUMENTS);
    CHECK_FALSE(std::filesystem::exists(missing));
}
