// テストのマクロは、テスト用のアセンブリだけで使える。
#define SDENGINE_TEST_ASSEMBLY
#include "Scene/ScriptTest.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Asset/AssetGuid.h"
#include "Asset/Font/TextLayout.h"
#include "Common/SaveFileGuard.h"
#include "Common/TestFiles.h"
#include "Common/TestGuid.h"
#include "Core/Async.h"
#include "Core/FrameTiming.h"
#include "Core/Guid.h"
#include "Core/Log.h"
#include "Core/Reflection/ClassId.h"
#include "Core/Reflection/Reflect.h"
#include "Core/TaskScheduler.h"
#include "Core/TaskVoid.h"
#include "EditorLink/UiSceneFixture.h"
#include "Runtime/ExitCodes.h"
#include "Runtime/ScriptTestRunner.h"
#include "Scene/ComponentRegistration.h"
#include "Scene/Entity.h"
#include "Scene/EntityInfo.h"
#include "Scene/LocalToWorld.h"
#include "Scene/Physics/BoxCollider.h"
#include "Scene/Physics/PhysicsMaterialProvider.h"
#include "Scene/Physics/PhysicsScene.h"
#include "Scene/Physics/Rigidbody.h"
#include "Scene/SaveFile.h"
#include "Scene/Scene.h"
#include "Scene/SceneManager.h"
#include "Scene/SceneWriter.h"
#include "Scene/System.h"
#include "Scene/SystemRegistry.h"
#include "Scene/Transform.h"
#include "Scene/UI/InputField.h"
#include "Scene/UI/Text.h"
#include "Scene/UI/UiFonts.h"
#include "Scene/UI/UiInputFieldDraw.h"

struct PlayTestCounter
{
    int32_t count = 0;
    float elapsed = 0.0f;
    int32_t system_updates = 0;
};

struct PlayTestSpawner
{
    int32_t frames = 0;
};

// 付けたシーンだけで、2 フレーム目に例外を投げさせる。
struct PlayTestThrower
{
    int32_t frames = 0;
};

SDENGINE_COMPONENT(PlayTestCounter, "Test", SDEngine::ClassId::Script, SDENGINE_FIELD(count), SDENGINE_FIELD(elapsed),
                   SDENGINE_FIELD(system_updates))
SDENGINE_COMPONENT(PlayTestSpawner, "Test", SDEngine::ClassId::Script, SDENGINE_FIELD(frames))
SDENGINE_COMPONENT(PlayTestThrower, "Test", SDEngine::ClassId::Script, SDENGINE_FIELD(frames))

// システムの登録表はプロセスに 1 つなので、ここのシステムは、ほかのテストの順番にも入る。
// そのため、どのシステムも、このファイルのコンポーネントだけを変える。
namespace
{
    using SDEngine::Tests::TestGuid;

    constexpr std::string_view COUNTER_HEADER_GUID = "0123456789abcdef0123456789abcdef";
    constexpr std::string_view SPAWNED_PREFAB_GUID = "aaaaaaaaaaaaaaaabbbbbbbbbbbbbbbb";

    struct PlayTestCounterSystem final : SDEngine::Scene::ISystem
    {
        int32_t updates = 0;

        void Update(SDEngine::Scene::SystemContext& context) override
        {
            ++this->updates;
            context.scene.ForEach<PlayTestCounter>([&](SDEngine::Scene::Entity entity) {
                PlayTestCounter& counter = entity.Get<PlayTestCounter>();
                counter.count += 1;
                counter.elapsed += context.time.delta_seconds;
                counter.system_updates = this->updates;
            });
        }
    };

    // 1 フレーム目に生成し、2 フレーム目に消す。
    struct PlayTestSpawnSystem final : SDEngine::Scene::ISystem
    {
        SDEngine::Guid spawned;

        void Update(SDEngine::Scene::SystemContext& context) override
        {
            context.scene.ForEach<PlayTestSpawner>([&](SDEngine::Scene::Entity entity) {
                const int32_t frame = ++entity.Get<PlayTestSpawner>().frames;
                if (frame == 1)
                {
                    this->spawned = context.scene.Instantiate(*SDEngine::Guid::Parse(SPAWNED_PREFAB_GUID), {}, {}, {});
                }
                else if (frame == 2)
                {
                    context.scene.Destroy(this->spawned);
                }
            });
        }
    };

    struct PlayTestThrowSystem final : SDEngine::Scene::ISystem
    {
        void Update(SDEngine::Scene::SystemContext& context) override
        {
            context.scene.ForEach<PlayTestThrower>([](SDEngine::Scene::Entity entity) {
                if (++entity.Get<PlayTestThrower>().frames == 2)
                {
                    throw std::runtime_error("システムの例外");
                }
            });
        }
    };
}

SDENGINE_SYSTEM(PlayTestCounterSystem, SDEngine::FrameTiming::Simulation)
SDENGINE_SYSTEM(PlayTestSpawnSystem, SDEngine::FrameTiming::Simulation)
SDENGINE_SYSTEM(PlayTestThrowSystem, SDEngine::FrameTiming::Simulation)

namespace
{
    constexpr std::string_view SWITCHER_NAME = "PlayTestSwitcher";
    // PlayTestSwitchSystem が、切り替えを頼む前に控えた、今のシーン。
    std::string switch_from_path;
    int32_t switch_from_index = -1;

    // 名前が SWITCHER_NAME のエンティティがあるシーンで、最初の Update に Counter のシーンへの切り替えを頼む。
    struct PlayTestSwitchSystem final : SDEngine::Scene::ISystem
    {
        bool is_done = false;

        void Update(SDEngine::Scene::SystemContext& context) override
        {
            if (this->is_done || context.scene_manager == nullptr)
            {
                return;
            }
            bool has_switcher = false;
            context.scene.ForEach<SDEngine::Scene::EntityInfo>([&](SDEngine::Scene::Entity entity) {
                has_switcher = has_switcher || entity.Read<SDEngine::Scene::EntityInfo>().name == SWITCHER_NAME;
            });
            if (!has_switcher)
            {
                return;
            }
            this->is_done = true;
            switch_from_path = context.scene_manager->GetActiveScene().path;
            switch_from_index = context.scene_manager->GetActiveScene().build_index;
            context.scene_manager->LoadScene("Counter");
        }
    };
}

SDENGINE_SYSTEM(PlayTestSwitchSystem, SDEngine::FrameTiming::Simulation)

// テストの登録表はプロセスに 1 つなので、わざと失敗させるテストも表に残る。
// どのケースも絞り込みを付けて、自分のテストだけを実行する。
namespace
{
    bool missing_scene_body_called = false;
    bool pending_resumed = false;

    // コンポーネントが無ければ、count が -1 の値を返す。Read は、無いとプロセスを止めるため。
    PlayTestCounter ReadCounter(SDEngine::Testing::PlayContext& ctx)
    {
        const auto entity = ctx.GetScene().FindEntity(TestGuid(1));
        if (!entity || !entity->Has<PlayTestCounter>())
        {
            return {.count = -1};
        }
        return entity->Read<PlayTestCounter>();
    }

    int32_t CountByName(SDEngine::Scene::Scene& scene, std::string_view name)
    {
        int32_t count = 0;
        scene.ForEach<SDEngine::Scene::EntityInfo>([&](SDEngine::Scene::Entity entity) {
            if (entity.Read<SDEngine::Scene::EntityInfo>().name == name)
            {
                ++count;
            }
        });
        return count;
    }

    SDEngine::TaskVoid MarkOnNextFrame()
    {
        co_await SDEngine::Async::NextFrame();
        pending_resumed = true;
    }

    SDENGINE_PLAY_TEST(PlayTestCounts, "Assets/Counter.scene")
    {
        const uint64_t first_frame = SDEngine::TaskScheduler::GetCurrent().GetFrameCount();
        ctx.Step(10);
        SDENGINE_CHECK_EQ(ReadCounter(ctx).count, 10);
        // BeginFrame を、Step ごとではなくフレームごとに呼ぶ。
        SDENGINE_CHECK_EQ(SDEngine::TaskScheduler::GetCurrent().GetFrameCount() - first_frame, uint64_t{10});
    }

    SDENGINE_PLAY_TEST(PlayTestElapsed, "Assets/Counter.scene")
    {
        ctx.Step(60);
        SDENGINE_CHECK_NEAR(ReadCounter(ctx).elapsed, 1.0f, 1e-4f);
    }

    // 名前の順に実行されるので、A が書き換えたあとに B が動く。
    constexpr uint32_t RELOAD_A_LINE = __LINE__ + 1;
    SDENGINE_PLAY_TEST(PlayTestReloadA, "Assets/Counter.scene")
    {
        ctx.Step(3);
        ctx.GetScene().FindEntity(TestGuid(1))->Get<PlayTestCounter>().count = 100;
        SDENGINE_CHECK_EQ(ReadCounter(ctx).count, 100);
    }

    SDENGINE_PLAY_TEST(PlayTestReloadB, "Assets/Counter.scene")
    {
        SDENGINE_CHECK_EQ(ReadCounter(ctx).count, 0);
        ctx.Step(1);
        SDENGINE_CHECK_EQ(ReadCounter(ctx).count, 1);
        SDENGINE_CHECK_EQ(ReadCounter(ctx).system_updates, 1);
    }

    SDENGINE_PLAY_TEST(PlayTestMissingScene, "Assets/Missing.scene")
    {
        missing_scene_body_called = true;
    }

    SDENGINE_PLAY_TEST(PlayTestBrokenScene, "Assets/Broken.scene")
    {
    }

    // 名前の順に実行されるので、A と B が例外を投げたあとに C が動く。
    constexpr uint32_t THROW_A_LINE = __LINE__ + 1;
    SDENGINE_PLAY_TEST(PlayTestThrowA, "Assets/Thrower.scene")
    {
        ctx.Step(5);
    }

    constexpr uint32_t THROW_B_LINE = __LINE__ + 1;
    SDENGINE_PLAY_TEST(PlayTestThrowB, "Assets/Counter.scene")
    {
        ctx.Step(3);
        throw std::runtime_error("テストの例外");
    }

    SDENGINE_PLAY_TEST(PlayTestThrowC, "Assets/Counter.scene")
    {
        ctx.Step(1);
        SDENGINE_CHECK_EQ(ReadCounter(ctx).count, 1);
    }

    // 名前の順に実行されるので、A が続きを残したあとに B が動く。
    SDENGINE_PLAY_TEST(PlayTestPendingA, "Assets/Counter.scene")
    {
        MarkOnNextFrame().Forget();
        ctx.Step(1);
        SDENGINE_CHECK(pending_resumed);

        // 次のフレームを待つ続きを残して終わる。
        pending_resumed = false;
        MarkOnNextFrame().Forget();
    }

    SDENGINE_PLAY_TEST(PlayTestPendingB, "Assets/Counter.scene")
    {
        ctx.Step(3);
        SDENGINE_CHECK(!pending_resumed);
    }

    struct PlayTestSaved
    {
        int32_t value = 0;
    };
    SDENGINE_STRUCT(PlayTestSaved, SDENGINE_FIELD(value))

    // 合図でなく時間で終わる。ランナーが書き込みを待つ所とスケジューラを壊す所の間に、合図を送る所が無いため。
    SDEngine::TaskVoid HoldWorkerForTwoSeconds()
    {
        co_await SDEngine::Async::SwitchToThreadPool();
        std::this_thread::sleep_for(std::chrono::seconds(2));
    }

    // ワーカーを全部ふさいで、書き込みを列に残したまま終わる。
    SDENGINE_PLAY_TEST(PlayTestSaveAsync, "Assets/Counter.scene")
    {
        const uint32_t worker_count = SDEngine::TaskScheduler::GetCurrent().GetWorkerCount();
        for (uint32_t index = 0; index < worker_count; ++index)
        {
            HoldWorkerForTwoSeconds().Forget();
        }
        const auto task = SDEngine::Scene::SaveFile::WriteAsync("play", PlayTestSaved{7});
    }

    SDENGINE_PLAY_TEST(PlayTestSwitchScene, "Assets/Switcher.scene")
    {
        ctx.Step(1);
        // 頼んだフレームは、前のシーンのまま。
        SDENGINE_CHECK_EQ(CountByName(ctx.GetScene(), SWITCHER_NAME), 1);
        SDENGINE_CHECK_EQ(ReadCounter(ctx).count, -1);
        SDENGINE_CHECK(switch_from_path == "Assets/Switcher.scene");
        SDENGINE_CHECK_EQ(switch_from_index, 0);
        ctx.Step(1);
        SDENGINE_CHECK_EQ(CountByName(ctx.GetScene(), SWITCHER_NAME), 0);
        SDENGINE_CHECK_EQ(ReadCounter(ctx).count, 1);
    }

    SDENGINE_PLAY_TEST(PlayTestSpawn, "Assets/Spawner.scene")
    {
        SDENGINE_CHECK_EQ(CountByName(ctx.GetScene(), "PlayTestSpawned"), 0);
        ctx.Step(1);
        SDENGINE_CHECK_EQ(CountByName(ctx.GetScene(), "PlayTestSpawned"), 1);
        ctx.Step(1);
        SDENGINE_CHECK_EQ(CountByName(ctx.GetScene(), "PlayTestSpawned"), 0);
    }

    // Input Field は TestGuid(2)、その Text Component は TestGuid(3)。
    SDENGINE_PLAY_TEST(PlayTestInputField, "Assets/InputField.scene")
    {
        using SDEngine::Scene::KeyCode;
        ctx.Step(1);
        ctx.MoveMouse(960, 540);
        ctx.PressMouseButton(0);
        ctx.Step(1);
        ctx.ReleaseMouseButton(0);
        ctx.Step(1);
        ctx.PressKey(KeyCode::LeftControl);
        ctx.PressKey(KeyCode::A);
        ctx.Step(1);
        ctx.ReleaseKey(KeyCode::A);
        ctx.PressKey(KeyCode::C);
        ctx.Step(1);
        ctx.ReleaseKey(KeyCode::C);
        ctx.ReleaseKey(KeyCode::LeftControl);
        ctx.PressKey(KeyCode::End);
        ctx.Step(1);
        ctx.ReleaseKey(KeyCode::End);
        ctx.PressKey(KeyCode::LeftControl);
        ctx.PressKey(KeyCode::V);
        ctx.Step(1);

        const auto field = ctx.GetScene().FindEntity(TestGuid(2));
        const auto text = ctx.GetScene().FindEntity(TestGuid(3));
        const bool has_draw = field && text && text->Has<SDEngine::Scene::UiInputFieldDraw>();
        SDENGINE_CHECK(has_draw);
        // Read は、コンポーネントが無いとプロセスを止める。
        if (!has_draw)
        {
            return;
        }
        // クリップボードがつながっていないと、貼り付けで増えない。
        SDENGINE_CHECK(field->Read<SDEngine::Scene::InputField>().text == "田中田中");
        // フォントがつながっていないと、字を並べられない。
        const auto& layout = text->Read<SDEngine::Scene::UiInputFieldDraw>().layout;
        SDENGINE_CHECK_EQ(layout ? layout->glyphs.size() : size_t{0}, size_t{4});
    }

    constexpr std::string_view SLIPPERY_MATERIAL_GUID = "5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a";

    // 床は TestGuid(1)、箱は TestGuid(2)。箱の Material は、2 つの摩擦が 0 で Minimum のアセット。
    SDENGINE_PLAY_TEST(PlayTestPhysicsMaterial, "Assets/PhysicsMaterial.scene")
    {
        // 1/60 秒が 2 回で、1 刻み進んで体ができる。
        ctx.Step(2);
        SDEngine::Scene::PhysicsScene* const physics = ctx.GetScene().GetPhysicsScene();
        const auto body = physics != nullptr ? physics->FindBody(TestGuid(2)) : std::nullopt;
        SDENGINE_CHECK(body.has_value());
        if (!body)
        {
            return;
        }
        physics->GetWorld().SetBodyVelocity(*body, SDEngine::Physics::BodyVelocity{{2.0f, 0.0f, 0.0f}, {}});
        ctx.Step(60);
        // 既定の摩擦 0.6 なら、1 秒たたずに止まる。
        SDENGINE_CHECK_NEAR(physics->GetWorld().GetBodyVelocity(*body).linear.x, 2.0f, 0.03f);
    }

    SDENGINE_PLAY_TEST(PlayTestWorldMatrix, "Assets/Counter.scene")
    {
        const auto entity = ctx.GetScene().FindEntity(TestGuid(1));
        const bool has_matrix = entity && entity->Has<SDEngine::Scene::LocalToWorld>();
        SDENGINE_CHECK(has_matrix);
        // Read は、コンポーネントが無いとプロセスを止める。
        if (!has_matrix)
        {
            return;
        }
        SDENGINE_CHECK_NEAR(entity->Read<SDEngine::Scene::LocalToWorld>().matrix._41, 1.0f, 1e-6f);
    }

    constexpr std::string_view SPAWNED_PREFAB_TEXT = "%YAML 1.1\n"
                                                     "%TAG !u! tag:unity3d.com,2011:\n"
                                                     "--- !u!1 &100\n"
                                                     "GameObject:\n"
                                                     "  serializedVersion: 1\n"
                                                     "  m_EntityGuid: 00000000000000010000000000000064\n"
                                                     "  m_Name: \"PlayTestSpawned\"\n"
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

    // TestGuid(1) のエンティティに、EntityInfo、Transform、Component を付けたシーンの文字。
    template <typename Component> std::string SceneText()
    {
        SDEngine::Scene::Scene scene;
        const auto entity = scene.CreateEntity(TestGuid(1));
        REQUIRE(entity.has_value());
        entity->Add(SDEngine::Scene::EntityInfo{.name = "target"});
        entity->Add(SDEngine::Scene::Transform{.local_position = {1.0f, 2.0f, 3.0f}});
        entity->Add(Component{});
        const auto text = SDEngine::Scene::WriteSceneYaml(scene);
        REQUIRE(text.has_value());
        return *text;
    }

    // 上面が y = 0 の床と、その上の箱。箱の Collider は SLIPPERY_MATERIAL_GUID の Material を指す。
    std::string PhysicsMaterialSceneText()
    {
        SDEngine::Scene::Scene scene;
        const auto floor = scene.CreateEntity(TestGuid(1));
        REQUIRE(floor.has_value());
        floor->Add(SDEngine::Scene::EntityInfo{.name = "floor"});
        floor->Add(SDEngine::Scene::Transform{.local_position = {0.0f, -0.5f, 0.0f}});
        SDEngine::Scene::BoxCollider floor_collider;
        floor_collider.size = {20.0f, 1.0f, 20.0f};
        floor->Add(floor_collider);

        const auto box = scene.CreateEntity(TestGuid(2));
        REQUIRE(box.has_value());
        box->Add(SDEngine::Scene::EntityInfo{.name = "box"});
        box->Add(SDEngine::Scene::Transform{.local_position = {0.0f, 0.5f, 0.0f}});
        const auto material = SDEngine::Asset::AssetGuid::Parse(SLIPPERY_MATERIAL_GUID);
        REQUIRE(material.has_value());
        SDEngine::Scene::BoxCollider box_collider;
        box_collider.material = SDEngine::AssetRef{.guid = material->GetGuid(), .file_id = 13400000};
        box->Add(box_collider);
        box->Add(SDEngine::Scene::Rigidbody{});

        const auto text = SDEngine::Scene::WriteSceneYaml(scene);
        REQUIRE(text.has_value());
        return *text;
    }

    // 1920 × 1080 の画面の中央に、400 × 60 の Input Field が 1 つのシーン。
    std::string InputFieldSceneText()
    {
        SDEngine::Tests::UiSceneFixture ui;
        SDEngine::Scene::Entity field = ui.MakeImage(ui.MakeCanvas(), {.size_delta = {400.0f, 60.0f}});
        SDEngine::Scene::Entity text =
            ui.MakeRect(field, {.anchor_min = {0.0f, 0.0f}, .anchor_max = {1.0f, 1.0f}, .size_delta = {0.0f, 0.0f}});
        text.Add(SDEngine::Scene::Text{.font_size = 32.0f});
        SDEngine::Scene::InputField component;
        component.target_graphic = {field.GetGuid()};
        component.text_component = {text.GetGuid()};
        component.text = "田中";
        field.Add(component);
        const auto yaml = SDEngine::Scene::WriteSceneYaml(ui.scene);
        REQUIRE(yaml.has_value());
        return *yaml;
    }

    // Counter のシーンと GUID が重ならないエンティティが 1 つのシーン。
    std::string SwitcherSceneText()
    {
        SDEngine::Scene::Scene scene;
        const auto entity = scene.CreateEntity(TestGuid(2));
        REQUIRE(entity.has_value());
        entity->Add(SDEngine::Scene::EntityInfo{.name = std::string(SWITCHER_NAME)});
        entity->Add(SDEngine::Scene::Transform{});
        const auto text = SDEngine::Scene::WriteSceneYaml(scene);
        REQUIRE(text.has_value());
        return *text;
    }

    // 一時フォルダに作る、テスト用のプロジェクト。終わるときに消す。
    struct TemporaryProject
    {
        std::filesystem::path root = SDEngine::Tests::MakeTemporaryDirectory();

        TemporaryProject()
        {
            // エディタが保存する形（.h の GUID で型を指す）にする。スクリプトの型の表を渡さない読み込みを落とすため。
            constexpr std::string_view TYPE_NAME_LINE = "  m_TypeName: \"PlayTestCounter\"\n";
            std::string counter = SceneText<PlayTestCounter>();
            const size_t position = counter.find(TYPE_NAME_LINE);
            REQUIRE(position != std::string::npos);
            counter.replace(position, TYPE_NAME_LINE.size(),
                            std::format("  m_Script: {{fileID: 11500000, guid: {}, type: 3}}\n", COUNTER_HEADER_GUID));
            this->Write("Assets/Counter.scene", counter);
            this->Write("Assets/PlayTestCounter.h", "struct PlayTestCounter {};\n");
            this->WriteMeta("Assets/PlayTestCounter.h.meta", COUNTER_HEADER_GUID);
            this->Write("Assets/Spawner.scene", SceneText<PlayTestSpawner>());
            this->Write("Assets/Spawned.prefab", SPAWNED_PREFAB_TEXT);
            this->WriteMeta("Assets/Spawned.prefab.meta", SPAWNED_PREFAB_GUID);
            this->Write("Assets/Thrower.scene", SceneText<PlayTestThrower>());
            this->Write("Assets/Broken.scene", "%YAML 1.1\n[broken\n");
            this->Write("Assets/Switcher.scene", SwitcherSceneText());
            this->Write("Assets/Settings/EditorBuildSettings.asset",
                        "%YAML 1.1\n--- !u!1045 &1\nEditorBuildSettings:\n  m_Scenes:\n"
                        "  - enabled: 1\n    path: Assets/Switcher.scene\n    guid: a1000000000000000000000000000001\n"
                        "  - enabled: 1\n    path: Assets/Counter.scene\n    guid: a1000000000000000000000000000002\n");
            this->Write("Assets/PhysicsMaterial.scene", PhysicsMaterialSceneText());
            this->Write("Assets/InputField.scene", InputFieldSceneText());
            this->Write("Assets/Slippery.physicMaterial",
                        "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!134 &13400000\nPhysicsMaterial:\n"
                        "  m_DynamicFriction: 0\n  m_StaticFriction: 0\n  m_FrictionCombine: 2\n");
            this->WriteMeta("Assets/Slippery.physicMaterial.meta", SLIPPERY_MATERIAL_GUID);
        }

        TemporaryProject(const TemporaryProject&) = delete;
        TemporaryProject& operator=(const TemporaryProject&) = delete;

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

    // 呼び出しの間に出たエラーのログを集める。
    struct ErrorLogCapture
    {
        std::vector<std::string> messages;
        SDEngine::LogSinkHandle handle;

        ErrorLogCapture()
            : handle(SDEngine::AddLogSink([this](const SDEngine::LogEntry& entry) {
                  if (entry.level == SDEngine::LogLevel::Error)
                  {
                      this->messages.push_back(entry.message);
                  }
              }))
        {
        }

        ErrorLogCapture(const ErrorLogCapture&) = delete;
        ErrorLogCapture& operator=(const ErrorLogCapture&) = delete;

        ~ErrorLogCapture()
        {
            SDEngine::RemoveLogSink(this->handle);
        }
    };

    struct TestRun
    {
        int32_t exit_code = 0;
        // 結果のファイルが無ければ null。
        nlohmann::json results;
    };

    // スケジューラを作らずに呼ぶ。Play のスケジューラは、テストごとにランナーが作る。
    TestRun RunTests(
        const std::filesystem::path& root, SDEngine::ScriptTestMode mode, std::string_view name_pattern,
        std::span<const SDEngine::Scene::SystemDesc> systems = SDEngine::Scene::SystemRegistry::Get().GetSystems())
    {
        const std::filesystem::path results_path = root / "results.json";
        TestRun run;
        run.exit_code = SDEngine::RunScriptTestsToFile(
            {.project_directory = root, .filter = std::format(R"(^Runtime\.Tests\.{}$)", name_pattern), .mode = mode},
            results_path, systems);
        if (std::filesystem::exists(results_path))
        {
            run.results = nlohmann::json::parse(SDEngine::Tests::ReadAllBytes(results_path));
        }
        return run;
    }

    bool Contains(std::string_view text, std::string_view part)
    {
        return text.find(part) != std::string_view::npos;
    }

    // 失敗の文を、doctest の出力に出す。
    std::string Dump(const TestRun& run)
    {
        return run.results.dump(2, ' ', false, nlohmann::json::error_handler_t::replace);
    }
}

TEST_CASE("PlayTest: Step(10) でシステムが 10 回動く")
{
    const TemporaryProject project;

    const TestRun run = RunTests(project.root, SDEngine::ScriptTestMode::Play, "PlayTestCounts");

    INFO(Dump(run));
    CHECK(run.exit_code == SDEngine::ExitCode::PASS);
    REQUIRE(run.results.is_object());
    CHECK(run.results["mode"] == "play");
    REQUIRE(run.results["tests"].size() == 1);
    const nlohmann::json& test = run.results["tests"][0];
    CHECK(test["passed"] == true);
    CHECK(test["failures"].empty());
    CHECK(test["frames"] == 10);
}

TEST_CASE("PlayTest: 1 フレームは 1/60 秒")
{
    const TemporaryProject project;

    const TestRun run = RunTests(project.root, SDEngine::ScriptTestMode::Play, "PlayTestElapsed");

    INFO(Dump(run));
    CHECK(run.exit_code == SDEngine::ExitCode::PASS);
    REQUIRE(run.results["tests"].size() == 1);
    CHECK(run.results["tests"][0]["passed"] == true);
    CHECK(run.results["tests"][0]["frames"] == 60);
}

TEST_CASE("PlayTest: 前のテストの変更を持ち越さない")
{
    const TemporaryProject project;

    const TestRun run = RunTests(project.root, SDEngine::ScriptTestMode::Play, "PlayTestReload.");

    INFO(Dump(run));
    CHECK(run.exit_code == SDEngine::ExitCode::PASS);
    REQUIRE(run.results["tests"].size() == 2);
    const nlohmann::json& tests = run.results["tests"];
    CHECK(tests[0]["name"] == "PlayTestReloadA");
    CHECK(tests[1]["name"] == "PlayTestReloadB");
    CHECK(tests[0]["passed"] == true);
    CHECK(tests[1]["passed"] == true);
    CHECK(tests[0]["frames"] == 3);
    CHECK(tests[1]["frames"] == 1);
}

TEST_CASE("PlayTest: 前のテストが残した続きを再開しない")
{
    const TemporaryProject project;
    pending_resumed = false;

    const TestRun run = RunTests(project.root, SDEngine::ScriptTestMode::Play, "PlayTestPending.");

    INFO(Dump(run));
    CHECK(run.exit_code == SDEngine::ExitCode::PASS);
    REQUIRE(run.results["tests"].size() == 2);
    const nlohmann::json& tests = run.results["tests"];
    CHECK(tests[0]["name"] == "PlayTestPendingA");
    CHECK(tests[1]["name"] == "PlayTestPendingB");
    CHECK(tests[0]["passed"] == true);
    CHECK(tests[1]["passed"] == true);
    CHECK(tests[0]["frames"] == 1);
    CHECK(tests[1]["frames"] == 3);
    CHECK_FALSE(pending_resumed);
}

TEST_CASE("PlayTest: 無いシーンのテストは失敗する")
{
    const TemporaryProject project;
    missing_scene_body_called = false;

    const TestRun run = RunTests(project.root, SDEngine::ScriptTestMode::Play, "PlayTestMissingScene");

    INFO(Dump(run));
    CHECK(run.exit_code == SDEngine::ExitCode::FAIL);
    REQUIRE(run.results["tests"].size() == 1);
    const nlohmann::json& test = run.results["tests"][0];
    CHECK(test["passed"] == false);
    REQUIRE(test["failures"].size() == 1);
    const nlohmann::json& failure = test["failures"][0];
    CHECK(failure["message"] == "シーンを読めない: Assets/Missing.scene: ファイルを開けない");
    CHECK(failure["file"] == "Assets/Missing.scene");
    CHECK(failure["line"] == 0);
    CHECK(test["frames"] == 0);
    CHECK_FALSE(missing_scene_body_called);
}

TEST_CASE("PlayTest: 読めないシーンの失敗は、シーンの行を指す")
{
    const TemporaryProject project;
    constexpr std::string_view PREFIX = "シーンを読めない: Assets/Broken.scene: ";

    const TestRun run = RunTests(project.root, SDEngine::ScriptTestMode::Play, "PlayTestBrokenScene");

    INFO(Dump(run));
    CHECK(run.exit_code == SDEngine::ExitCode::FAIL);
    REQUIRE(run.results["tests"].size() == 1);
    const nlohmann::json& test = run.results["tests"][0];
    REQUIRE(test["failures"].size() == 1);
    const nlohmann::json& failure = test["failures"][0];
    const std::string message = failure["message"].get<std::string>();
    CHECK(message.starts_with(PREFIX));
    CHECK(message.size() > PREFIX.size());
    CHECK(failure["file"] == "Assets/Broken.scene");
    CHECK(failure["line"] == 2);
    CHECK(test["frames"] == 0);
}

TEST_CASE("PlayTest: 例外を投げたテストは失敗し、次のテストが動く")
{
    const TemporaryProject project;

    const TestRun run = RunTests(project.root, SDEngine::ScriptTestMode::Play, "PlayTestThrow.");

    INFO(Dump(run));
    CHECK(run.exit_code == SDEngine::ExitCode::FAIL);
    REQUIRE(run.results["tests"].size() == 3);
    const nlohmann::json& tests = run.results["tests"];
    CHECK(tests[0]["passed"] == false);
    CHECK(tests[1]["passed"] == false);
    CHECK(tests[2]["passed"] == true);
    const std::string_view messages[] = {"システムの例外", "テストの例外"};
    const uint32_t lines[] = {THROW_A_LINE, THROW_B_LINE};
    const uint32_t frames[] = {1, 3};
    for (size_t index = 0; index < 2; ++index)
    {
        CAPTURE(index);
        REQUIRE(tests[index]["failures"].size() == 1);
        const nlohmann::json& failure = tests[index]["failures"][0];
        CHECK(Contains(failure["message"].get<std::string>(), messages[index]));
        CHECK(failure["file"].get<std::string>().ends_with("PlayTestTests.cpp"));
        CHECK(failure["line"] == lines[index]);
        CHECK(tests[index]["frames"] == frames[index]);
    }
    CHECK(tests[2]["frames"] == 1);
}

TEST_CASE("PlayTest: システムのコンストラクタの例外はテストの失敗になり、次のテストが動く")
{
    const TemporaryProject project;
    uint32_t factory_calls = 0;
    const std::array<SDEngine::Scene::SystemDesc, 1> systems = {{
        {.name = "ThrowOnce",
         .factory = [&factory_calls]() -> std::unique_ptr<SDEngine::Scene::ISystem> {
             if (++factory_calls == 1)
             {
                 throw std::runtime_error("コンストラクタの例外");
             }
             return std::make_unique<PlayTestCounterSystem>();
         }},
    }};

    const TestRun run = RunTests(project.root, SDEngine::ScriptTestMode::Play, "PlayTestReload.", systems);

    INFO(Dump(run));
    CHECK(run.exit_code == SDEngine::ExitCode::FAIL);
    REQUIRE(run.results["tests"].size() == 2);
    const nlohmann::json& tests = run.results["tests"];
    CHECK(tests[0]["passed"] == false);
    CHECK(tests[1]["passed"] == true);
    REQUIRE(tests[0]["failures"].size() == 1);
    const nlohmann::json& failure = tests[0]["failures"][0];
    CHECK(Contains(failure["message"].get<std::string>(), "コンストラクタの例外"));
    CHECK(failure["file"].get<std::string>().ends_with("PlayTestTests.cpp"));
    CHECK(failure["line"] == RELOAD_A_LINE);
    CHECK(tests[0]["frames"] == 0);
    CHECK(tests[1]["frames"] == 1);
}

TEST_CASE("PlayTest: システムの順番が循環していると、終了コード 2")
{
    const TemporaryProject project;
    const auto factory = []() -> std::unique_ptr<SDEngine::Scene::ISystem> {
        return std::make_unique<PlayTestCounterSystem>();
    };
    const std::array<SDEngine::Scene::SystemDesc, 2> systems = {{
        {.name = "CycleA", .after = {"CycleB"}, .factory = factory},
        {.name = "CycleB", .after = {"CycleA"}, .factory = factory},
    }};
    ErrorLogCapture errors;

    const TestRun run = RunTests(project.root, SDEngine::ScriptTestMode::Play, "PlayTestCounts", systems);

    CHECK(run.exit_code == SDEngine::ExitCode::BAD_ARGUMENTS);
    CHECK(run.results.is_null());
    REQUIRE(errors.messages.size() == 1);
    CHECK(Contains(errors.messages[0], "CycleA"));
    CHECK(Contains(errors.messages[0], "CycleB"));
}

TEST_CASE("PlayTest: 生成と削除が Step のあとに見える")
{
    const TemporaryProject project;

    const TestRun run = RunTests(project.root, SDEngine::ScriptTestMode::Play, "PlayTestSpawn");

    INFO(Dump(run));
    CHECK(run.exit_code == SDEngine::ExitCode::PASS);
    REQUIRE(run.results["tests"].size() == 1);
    CHECK(run.results["tests"][0]["passed"] == true);
    CHECK(run.results["tests"][0]["frames"] == 2);
}

TEST_CASE("PlayTest: 最初のフレームの前にワールドの行列がある")
{
    const TemporaryProject project;

    const TestRun run = RunTests(project.root, SDEngine::ScriptTestMode::Play, "PlayTestWorldMatrix");

    INFO(Dump(run));
    CHECK(run.exit_code == SDEngine::ExitCode::PASS);
    REQUIRE(run.results["tests"].size() == 1);
    CHECK(run.results["tests"][0]["passed"] == true);
    CHECK(run.results["tests"][0]["frames"] == 0);
}

TEST_CASE("PlayTest: edit は PlayMode のテストを実行しない")
{
    const TemporaryProject project;

    const TestRun run = RunTests(project.root, SDEngine::ScriptTestMode::Edit, "PlayTestCounts");

    CHECK(run.exit_code == SDEngine::ExitCode::PASS);
    REQUIRE(run.results.is_object());
    CHECK(run.results["mode"] == "edit");
    CHECK(run.results["tests"].empty());
}

TEST_CASE("play tests: physics materials reach the scene")
{
    const TemporaryProject project;

    const TestRun run = RunTests(project.root, SDEngine::ScriptTestMode::Play, "PlayTestPhysicsMaterial");

    INFO(Dump(run));
    CHECK(run.exit_code == SDEngine::ExitCode::PASS);
    REQUIRE(run.results["tests"].size() == 1);
    CHECK(run.results["tests"][0]["passed"] == true);
    // ランナーが作った入口は、終わったら残さない。
    CHECK(SDEngine::Scene::GetPhysicsMaterialProvider() == nullptr);
}

TEST_CASE("PlayTest: スクリプトがシーンを切り替えられる")
{
    const TemporaryProject project;

    const TestRun run = RunTests(project.root, SDEngine::ScriptTestMode::Play, "PlayTestSwitchScene");

    INFO(Dump(run));
    CHECK(run.exit_code == SDEngine::ExitCode::PASS);
    REQUIRE(run.results["tests"].size() == 1);
    CHECK(run.results["tests"][0]["passed"] == true);
    CHECK(run.results["tests"][0]["frames"] == 2);
}

TEST_CASE("PlayTest: Input Field にフォントとクリップボードがつながる")
{
    const TemporaryProject project;

    const TestRun run = RunTests(project.root, SDEngine::ScriptTestMode::Play, "PlayTestInputField");

    INFO(Dump(run));
    CHECK(run.exit_code == SDEngine::ExitCode::PASS);
    REQUIRE(run.results["tests"].size() == 1);
    CHECK(run.results["tests"][0]["passed"] == true);
    CHECK(run.results["tests"][0]["failures"].empty());
    // 実行のあとに、消えた FontLibrary を指したままにしない。
    CHECK(SDEngine::Scene::GetUiFonts() == nullptr);
}

TEST_CASE("PlayTest: 裏の書き込みを待ってから終わる")
{
    const TemporaryProject project;
    const SDEngine::Tests::SaveFileGuard guard;

    const TestRun run = RunTests(project.root, SDEngine::ScriptTestMode::Play, "PlayTestSaveAsync");

    INFO(Dump(run));
    CHECK(run.exit_code == SDEngine::ExitCode::PASS);
    REQUIRE(std::filesystem::exists(guard.GetFile("play")));
    const auto save = SDEngine::Scene::SaveFile::Read<PlayTestSaved>("play");
    REQUIRE(save.has_value());
    CHECK(save->value.value == 7);
}
