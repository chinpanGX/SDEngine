#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <latch>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <doctest/doctest.h>

#include <Windows.h>

#include "Asset/AssetRegistry.h"
#include "Asset/PrefabExpander.h"
#include "Common/AllocationCounter.h"
#include "Common/TemporaryDirectory.h"
#include "Core/Async.h"
#include "Core/OperationCanceledException.h"
#include "Core/TaskVoid.h"
#include "Scene/MeshFilter.h"
#include "Scene/MeshRenderer.h"
#include "Scene/PlayerPrefs.h"
#include "Scene/Physics/MeshCollider.h"
#include "Scene/SceneAssetPreloader.h"
#include "Scene/SceneAssetReferences.h"
#include "Scene/SceneLoadOperation.h"
#include "Scene/SceneManagerTestScene.h"
#include "Scene/SceneMembership.h"
#include "Scene/UI/Image.h"
#include "Scene/Volume.h"

// シーンを裏で読む（LoadSceneAsync）。
namespace
{
    using SDEngine::AssetRef;
    using SDEngine::FrameTiming;
    using SDEngine::Guid;
    using SDEngine::Scene::PlayState;
    using SDEngine::Scene::Scene;
    using SDEngine::Scene::SceneEvent;
    using SDEngine::Scene::SceneEventType;
    using SDEngine::Scene::SceneLoadOperation;
    using SDEngine::Scene::SceneMembership;
    using SDEngine::Scene::SystemContext;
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
    using SDEngine::Tests::WAIT_LIMIT;
    using SDEngine::Tests::WaitUntil;

    using Operation = std::shared_ptr<SceneLoadOperation>;

    constexpr size_t INITIALIZATION = static_cast<size_t>(FrameTiming::Initialization);
    constexpr size_t FIXED_UPDATE = static_cast<size_t>(FrameTiming::FixedUpdate);
    constexpr size_t SIMULATION = static_cast<size_t>(FrameTiming::Simulation);
    constexpr size_t NO_STAGE = SDEngine::FRAME_TIMING_COUNT;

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

    // シーンの文字列を引く関数の前に置く。ワーカーを止め、読んだスレッドを数える。
    struct WorkerGate
    {
        std::latch release{1};
        std::thread::id main_thread = std::this_thread::get_id();
        std::atomic<bool> is_closed = false;
        std::atomic<uint32_t> main_reads = 0;
        std::atomic<uint32_t> entered = 0;
        std::atomic<uint32_t> exited = 0;
    };

    // SetSources（Start）の前に呼ぶ。メインスレッドからの呼び出しは止めない。
    [[nodiscard]] std::shared_ptr<WorkerGate> InstallGate(SceneSwitchFixture& fixture, bool is_closed = false)
    {
        auto gate = std::make_shared<WorkerGate>();
        gate->is_closed = is_closed;
        fixture.sources.scenes = [gate,
                                  inner = fixture.sources.scenes](std::string_view path) -> std::optional<std::string> {
            if (std::this_thread::get_id() == gate->main_thread)
            {
                ++gate->main_reads;
                return inner(path);
            }
            struct Exit
            {
                WorkerGate& gate;
                ~Exit()
                {
                    ++this->gate.exited;
                }
            };
            ++gate->entered;
            const Exit exit{*gate};
            if (gate->is_closed)
            {
                gate->release.wait();
            }
            return inner(path);
        };
        return gate;
    }

    // ワーカーを進め、読む元の関数を抜けるまで待つ。フィクスチャを壊す前に呼ぶ。
    void ReleaseGate(WorkerGate& gate)
    {
        if (gate.is_closed.exchange(false))
        {
            gate.release.count_down();
        }
        REQUIRE(WaitUntil([&gate]() { return gate.entered.load() == gate.exited.load(); }));
    }

    SceneSwitchFixture::Callback Once(SceneSwitchFixture::Callback callback)
    {
        return [callback = std::move(callback), is_done = false](SystemContext& context) mutable {
            if (!is_done)
            {
                is_done = true;
                callback(context);
            }
        };
    }

    // 最初の 1 回だけ、name のシーンを裏で読むように頼む。
    SceneSwitchFixture::Callback LoadAsyncOnce(std::string name, Operation& out, bool is_allowed = true)
    {
        return Once([name = std::move(name), &out, is_allowed](SystemContext& context) {
            out = context.scene_manager->LoadSceneAsync(name);
            if (out != nullptr)
            {
                out->SetSceneActivationAllowed(is_allowed);
            }
        });
    }

    // 進みを手で決める、先に読む入口の偽物。
    class FakePreloader final : public SDEngine::Scene::ISceneAssetPreloader
    {
      public:
        void Begin(std::span<const AssetRef> new_references,
                   std::span<const SDEngine::Scene::MeshShapeRequest> new_shapes) override
        {
            this->shapes.assign(new_shapes.begin(), new_shapes.end());
            ++this->begin_count;
            this->references.assign(new_references.begin(), new_references.end());
        }

        [[nodiscard]] float GetProgress() const override
        {
            return this->progress;
        }

        void Commit() override
        {
            ++this->commit_count;
        }

        void Cancel() override
        {
            ++this->cancel_count;
        }

        float progress = 0.0f;
        uint32_t begin_count = 0;
        uint32_t commit_count = 0;
        uint32_t cancel_count = 0;
        std::vector<AssetRef> references;
        std::vector<SDEngine::Scene::MeshShapeRequest> shapes;
    };

    struct WaitRecord
    {
        uint32_t resumed_count = 0;
        uint32_t entity_count = 0;
        size_t stage = NO_STAGE;
        bool is_canceled = false;
        bool is_failed = false;
        std::string message;
    };

    SDEngine::TaskVoid WaitFor(Operation operation, std::shared_ptr<WaitRecord> record, Scene* scene,
                               const size_t* stage)
    {
        try
        {
            co_await SceneLoadOperation::Wait(operation);
            ++record->resumed_count;
            record->entity_count = scene->GetEntityCount();
            record->stage = *stage;
        }
        catch (const SDEngine::OperationCanceledException&)
        {
            record->is_canceled = true;
        }
        catch (const std::runtime_error& error)
        {
            record->is_failed = true;
            record->message = error.what();
        }
    }

    [[nodiscard]] std::string Describe(const SceneEvent& event)
    {
        return (event.type == SceneEventType::Loaded ? "L:" : "U:") + event.scene.name;
    }

    // 毎フレーム（停止中も）、切り替えの知らせを out に足す。
    void RecordEvents(SceneSwitchFixture& fixture, std::vector<std::string>& out)
    {
        fixture.on_always = [&out](SystemContext& context) {
            for (const SceneEvent& event : context.scene_manager->GetSceneEvents())
            {
                out.push_back(Describe(event));
            }
        };
    }

    enum class LoadKind : uint8_t
    {
        AllLoadScene,
        AllAsync,
        AsyncThenLoadScene,
    };

    struct KeptResult
    {
        std::string yaml;
        uint32_t entity_count = 0;
        uint32_t new_count = 0;
        bool has_kept_root = false;
        bool has_kept_child = false;
    };

    // A1（子は A3）を残し、B、壊れた C、A の順に読む。
    [[nodiscard]] KeptResult LoadWithKeptEntity(LoadKind kind)
    {
        SceneSwitchFixture fixture;
        fixture.AddDefaultScenes();
        fixture.AddScene("C", std::string("%YAML 1.1\n--- !u!1 &1\nGameObject:\n  m_Name: [\n"));
        fixture.Start("A");
        std::vector<Operation> operations;
        fixture.on_stage[SIMULATION] = Once([&](SystemContext& context) {
            context.scene_manager->DontDestroyOnLoad(*context.scene.FindEntity(TestGuid(101)));
            if (kind == LoadKind::AllLoadScene)
            {
                context.scene_manager->LoadScene("B");
            }
            else
            {
                operations.push_back(context.scene_manager->LoadSceneAsync("B"));
                operations.back()->SetSceneActivationAllowed(kind == LoadKind::AllAsync);
            }
            for (const std::string_view name : {"C", "A"})
            {
                if (kind == LoadKind::AllAsync)
                {
                    operations.push_back(context.scene_manager->LoadSceneAsync(name));
                }
                else
                {
                    context.scene_manager->LoadScene(name);
                }
            }
        });
        fixture.RunFrame();
        fixture.RunFrame();
        if (kind == LoadKind::AllAsync)
        {
            REQUIRE(RunFramesUntil(fixture, [&]() { return operations.back()->IsDone(); }));
        }

        KeptResult result;
        result.entity_count = fixture.scene.GetEntityCount();
        result.has_kept_root = fixture.scene.FindEntity(TestGuid(101)).has_value();
        result.has_kept_child = fixture.scene.FindEntity(TestGuid(103)).has_value();
        fixture.scene.ForEach<SceneMembership>([&result](SDEngine::Scene::Entity entity) {
            if (entity.Read<SceneMembership>().load_index == 3)
            {
                ++result.new_count;
            }
        });
        const auto yaml = SDEngine::Scene::WriteSceneYaml(fixture.scene);
        REQUIRE(yaml.has_value());
        result.yaml = *yaml;
        return result;
    }

    enum class BrokenKind : uint8_t
    {
        NoText,
        BadYaml,
        DuplicateGuid,
        SourceThrows,
    };

    struct BrokenResult
    {
        std::vector<std::string> errors;
        std::shared_ptr<WaitRecord> wait = std::make_shared<WaitRecord>();
        bool is_failed = false;
        bool is_done = false;
        uint32_t entity_count = 0;
        uint32_t switch_count = 0;
    };

    // 読めない C と、その後ろの A を頼む。
    [[nodiscard]] BrokenResult LoadBrokenScene(BrokenKind kind, bool is_async)
    {
        SceneLogCapture log;
        SceneSwitchFixture fixture;
        fixture.AddDefaultScenes();
        switch (kind)
        {
        case BrokenKind::NoText:
        case BrokenKind::SourceThrows:
            fixture.AddScene("C", std::nullopt);
            break;
        case BrokenKind::BadYaml:
            fixture.AddScene("C", std::string("%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!1 &100\n"
                                              "GameObject:\n  m_Name: [\n"));
            break;
        case BrokenKind::DuplicateGuid: {
            const std::array<SwitchEntity, 2> rows = {{{.id = 301, .name = "C1"}, {.id = 302, .name = "C2"}}};
            std::string text = MakeSceneYaml(rows);
            const std::string from = TestGuid(302).ToString();
            const size_t at = text.find(from);
            REQUIRE(at != std::string::npos);
            text.replace(at, from.size(), TestGuid(301).ToString());
            fixture.AddScene("C", std::move(text));
            break;
        }
        }
        if (kind == BrokenKind::SourceThrows)
        {
            fixture.sources.scenes = [inner =
                                          fixture.sources.scenes](std::string_view path) -> std::optional<std::string> {
                if (path == SceneSwitchFixture::PathOf("C"))
                {
                    throw std::runtime_error("source failed");
                }
                return inner(path);
            };
        }
        fixture.Start("B");

        BrokenResult result;
        Operation broken;
        Operation next;
        size_t stage = NO_STAGE;
        fixture.on_stage[SIMULATION] = Once([&](SystemContext& context) {
            if (is_async)
            {
                broken = context.scene_manager->LoadSceneAsync("C");
                next = context.scene_manager->LoadSceneAsync("A");
                WaitFor(broken, result.wait, &context.scene, &stage).Forget();
            }
            else
            {
                context.scene_manager->LoadScene("C");
                context.scene_manager->LoadScene("A");
            }
        });
        fixture.RunFrame();
        fixture.RunFrame();
        if (is_async)
        {
            REQUIRE(broken != nullptr);
            REQUIRE(next != nullptr);
            REQUIRE(RunFramesUntil(fixture, [&]() { return next->IsDone(); }));
            // 待っている続きが、例外を受け取るまで回す。
            REQUIRE(RunFramesUntil(fixture, [&]() { return result.wait->is_failed || result.wait->is_canceled; }));
            result.is_failed = broken->IsFailed();
            result.is_done = broken->IsDone();
        }
        result.errors = log.errors;
        result.entity_count = fixture.scene.GetEntityCount();
        result.switch_count = fixture.manager.GetSwitchCount();
        return result;
    }

    [[nodiscard]] float PositionX(Scene& scene, uint32_t id)
    {
        return scene.FindEntity(TestGuid(id))->Read<SDEngine::Scene::Transform>().local_position.x;
    }
}

TEST_CASE("scene load async: progress never goes down")
{
    SceneSwitchFixture fixture;
    FakePreloader preloader;
    fixture.AddDefaultScenes();
    fixture.Start("A");
    fixture.manager.SetAssetPreloader(&preloader);
    Operation operation;
    fixture.on_stage[SIMULATION] = LoadAsyncOnce("B", operation);

    std::vector<float> samples;
    REQUIRE(RunFramesUntil(fixture, [&]() {
        if (operation != nullptr)
        {
            samples.push_back(operation->GetProgress());
        }
        return preloader.begin_count == 1;
    }));
    for (const float progress : {0.5f, 0.3f})
    {
        preloader.progress = progress;
        fixture.RunFrame();
        samples.push_back(operation->GetProgress());
        CHECK_FALSE(operation->IsDone());
        CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT);
    }
    CHECK(std::ranges::all_of(samples, [](float value) { return value <= READY; }));
    CHECK(samples.back() == doctest::Approx(0.5f));

    preloader.progress = 1.0f;
    fixture.RunFrame();
    samples.push_back(operation->GetProgress());
    CHECK(std::ranges::is_sorted(samples));
    CHECK(operation->GetProgress() == 1.0f);
    CHECK(operation->IsDone());
    CHECK(preloader.commit_count == 1);
    CHECK(fixture.scene.GetEntityCount() == SCENE_B_COUNT);
    fixture.manager.SetAssetPreloader(nullptr);
}

TEST_CASE("scene load async: activation waits until it is allowed")
{
    SceneSwitchFixture fixture;
    fixture.AddDefaultScenes();
    fixture.Start("A");
    Operation operation;
    fixture.on_stage[SIMULATION] = LoadAsyncOnce("B", operation, false);
    REQUIRE(RunFramesUntil(fixture, [&]() { return operation != nullptr && operation->GetProgress() >= READY; }));

    for (uint32_t frame = 0; frame < 10; ++frame)
    {
        fixture.RunFrame();
        CHECK(operation->GetProgress() == READY);
        CHECK_FALSE(operation->IsDone());
        CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT);
    }

    fixture.on_stage[SIMULATION] = Once([&](SystemContext&) { operation->SetSceneActivationAllowed(true); });
    fixture.RunFrame();
    CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT);

    uint32_t count_at_initialization = 0;
    fixture.on_stage[INITIALIZATION] = [&](SystemContext& context) {
        count_at_initialization = context.scene.GetEntityCount();
    };
    fixture.RunFrame();
    CHECK(count_at_initialization == SCENE_B_COUNT);
    CHECK(operation->IsDone());
    CHECK(operation->GetProgress() == 1.0f);
}

TEST_CASE("scene load async: two loads finish in order")
{
    SceneSwitchFixture fixture;
    fixture.AddDefaultScenes();
    fixture.Start("A");
    std::vector<std::string> events;
    RecordEvents(fixture, events);
    Operation first;
    Operation second;
    fixture.on_stage[SIMULATION] = Once([&](SystemContext& context) {
        first = context.scene_manager->LoadSceneAsync("B");
        first->SetSceneActivationAllowed(false);
        second = context.scene_manager->LoadSceneAsync("A");
    });
    REQUIRE(RunFramesUntil(fixture, [&]() { return first != nullptr && first->GetProgress() >= READY; }));
    for (uint32_t frame = 0; frame < 5; ++frame)
    {
        fixture.RunFrame();
        CHECK(second->GetProgress() == 0.0f);
    }

    first->SetSceneActivationAllowed(true);
    REQUIRE(RunFramesUntil(fixture, [&]() { return second->IsDone(); }));
    CHECK(first->IsDone());
    CHECK(events == std::vector<std::string>{"U:A", "L:B", "U:B", "L:A"});
    CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT);
}

TEST_CASE("scene load async: LoadScene ends the wait")
{
    SceneSwitchFixture fixture;
    fixture.AddDefaultScenes();
    std::shared_ptr<WorkerGate> gate;
    Operation operation;
    SUBCASE("the scene waits at 0.9")
    {
        gate = InstallGate(fixture);
        fixture.Start("A");
        fixture.on_stage[SIMULATION] = LoadAsyncOnce("B", operation, false);
        REQUIRE(RunFramesUntil(fixture, [&]() { return operation != nullptr && operation->GetProgress() >= READY; }));
    }
    SUBCASE("the worker is still reading")
    {
        gate = InstallGate(fixture, true);
        fixture.Start("A");
        fixture.on_stage[SIMULATION] = LoadAsyncOnce("B", operation, false);
        REQUIRE(RunFramesUntil(fixture, [&]() { return gate->entered.load() == 1; }));
    }
    std::vector<std::string> events;
    RecordEvents(fixture, events);
    fixture.on_stage[SIMULATION] = Once([](SystemContext& context) { context.scene_manager->LoadScene("A"); });
    fixture.RunFrame();
    CHECK(events.empty());

    fixture.RunFrame();
    CHECK(events == std::vector<std::string>{"U:A", "L:B", "U:B", "L:A"});
    CHECK(operation->IsDone());
    CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT);
    ReleaseGate(*gate);
}

TEST_CASE("scene load async: a kept entity gets the same GUIDs as LoadScene")
{
    const KeptResult expected = LoadWithKeptEntity(LoadKind::AllLoadScene);
    REQUIRE(expected.entity_count == 5);
    KeptResult actual;
    SUBCASE("every scene is loaded in the background")
    {
        actual = LoadWithKeptEntity(LoadKind::AllAsync);
    }
    SUBCASE("LoadScene ends a waiting background load")
    {
        actual = LoadWithKeptEntity(LoadKind::AsyncThenLoadScene);
    }
    CHECK(actual.entity_count == 5);
    CHECK(actual.has_kept_root);
    CHECK(actual.has_kept_child);
    CHECK(actual.new_count == 3);
    CHECK(actual.yaml == expected.yaml);
}

TEST_CASE("scene load async: a scene that is not in the list returns null")
{
    SceneLogCapture log;
    SceneSwitchFixture fixture;
    fixture.AddDefaultScenes();
    fixture.Start("A");
    bool are_all_null = false;
    fixture.on_stage[SIMULATION] = Once([&](SystemContext& context) {
        are_all_null = context.scene_manager->LoadSceneAsync("C") == nullptr &&
                       context.scene_manager->LoadSceneAsync(2) == nullptr &&
                       context.scene_manager->LoadSceneAsync(-1) == nullptr;
    });
    fixture.RunFrame();
    fixture.RunFrame();
    CHECK(are_all_null);
    CHECK(log.errors.size() == 3);
    CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT);
}

TEST_CASE("scene load async: not playing returns null with a warning")
{
    SceneLogCapture log;
    SceneSwitchFixture fixture;
    fixture.AddDefaultScenes();
    fixture.controller.SetState(PlayState::Stopped);
    fixture.Start("A");
    bool is_null = false;
    fixture.on_always =
        Once([&](SystemContext& context) { is_null = context.scene_manager->LoadSceneAsync("B") == nullptr; });
    fixture.RunFrame();
    CHECK(is_null);
    CHECK(log.warnings.size() == 1);

    fixture.controller.SetState(PlayState::Playing);
    for (uint32_t frame = 0; frame < 5; ++frame)
    {
        fixture.RunFrame();
    }
    CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT);
    CHECK(fixture.manager.GetSwitchCount() == 0);
}

TEST_CASE("scene load async: a paused game does not activate")
{
    SceneSwitchFixture fixture;
    FakePreloader preloader;
    fixture.AddDefaultScenes();
    fixture.Start("A");
    fixture.manager.SetAssetPreloader(&preloader);
    Operation operation;
    fixture.on_stage[SIMULATION] = LoadAsyncOnce("B", operation);
    REQUIRE(RunFramesUntil(fixture, [&]() { return preloader.begin_count == 1; }));

    preloader.progress = 1.0f;
    fixture.controller.SetState(PlayState::Paused);
    for (uint32_t frame = 0; frame < 3; ++frame)
    {
        fixture.RunFrame();
        CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT);
        CHECK_FALSE(operation->IsDone());
    }
    fixture.controller.RequestStep();
    fixture.RunFrame();
    CHECK(fixture.scene.GetEntityCount() == SCENE_B_COUNT);
    CHECK(operation->IsDone());
    fixture.manager.SetAssetPreloader(nullptr);
}

TEST_CASE("scene load async: every waiter resumes after the scene exists")
{
    SceneSwitchFixture fixture;
    fixture.AddDefaultScenes();
    fixture.Start("A");
    size_t stage = NO_STAGE;
    for (size_t index = 0; index < SDEngine::FRAME_TIMING_COUNT; ++index)
    {
        fixture.on_stage[index] = [&stage, index](SystemContext&) { stage = index; };
    }
    Operation operation;
    const std::array<std::shared_ptr<WaitRecord>, 2> records = {std::make_shared<WaitRecord>(),
                                                                std::make_shared<WaitRecord>()};
    fixture.on_stage[SIMULATION] = [&, is_started = false](SystemContext& context) mutable {
        stage = SIMULATION;
        if (!is_started)
        {
            is_started = true;
            operation = context.scene_manager->LoadSceneAsync("B");
            for (const std::shared_ptr<WaitRecord>& record : records)
            {
                WaitFor(operation, record, &context.scene, &stage).Forget();
            }
        }
    };
    REQUIRE(RunFramesUntil(fixture, [&]() { return operation != nullptr && operation->IsDone(); }));
    // 作ったフレームの続きを数えたあとも、もう 1 回は再開しない。
    fixture.RunFrame();
    for (const std::shared_ptr<WaitRecord>& record : records)
    {
        CHECK(record->resumed_count == 1);
        // Simulation の続きは、FixedUpdate のシステムのあと、Simulation のシステムの前に再開する。
        CHECK((record->stage == FIXED_UPDATE || record->stage == SIMULATION));
        CHECK(record->entity_count == SCENE_B_COUNT);
    }
}

TEST_CASE("scene load async: stopping cancels every request")
{
    SceneSwitchFixture fixture;
    FakePreloader preloader;
    fixture.AddDefaultScenes();
    std::shared_ptr<WorkerGate> gate;
    uint32_t expected_cancel_count = 1;
    bool is_first_allowed = true;
    SUBCASE("while the worker reads")
    {
        gate = InstallGate(fixture, true);
        expected_cancel_count = 0;
    }
    SUBCASE("while the assets load")
    {
        gate = InstallGate(fixture);
        preloader.progress = 0.5f;
    }
    SUBCASE("while the scene waits at 0.9")
    {
        gate = InstallGate(fixture);
        preloader.progress = 1.0f;
        is_first_allowed = false;
    }
    fixture.Start("A");
    fixture.manager.SetAssetPreloader(&preloader);
    std::vector<std::string> events;
    RecordEvents(fixture, events);
    Operation first;
    Operation second;
    size_t stage = NO_STAGE;
    const std::array<std::shared_ptr<WaitRecord>, 2> records = {std::make_shared<WaitRecord>(),
                                                                std::make_shared<WaitRecord>()};
    fixture.on_stage[SIMULATION] = Once([&](SystemContext& context) {
        first = context.scene_manager->LoadSceneAsync("B");
        first->SetSceneActivationAllowed(is_first_allowed);
        second = context.scene_manager->LoadSceneAsync("A");
        WaitFor(first, records[0], &context.scene, &stage).Forget();
        WaitFor(second, records[1], &context.scene, &stage).Forget();
    });
    if (expected_cancel_count == 0)
    {
        REQUIRE(RunFramesUntil(fixture, [&]() { return gate->entered.load() == 1; }));
    }
    else
    {
        REQUIRE(RunFramesUntil(fixture, [&]() { return preloader.begin_count == 1; }));
        fixture.RunFrame();
    }

    fixture.controller.SetState(PlayState::Stopped);
    fixture.RunFrame();
    ReleaseGate(*gate);
    fixture.controller.SetState(PlayState::Playing);
    for (uint32_t frame = 0; frame < 5; ++frame)
    {
        fixture.RunFrame();
    }

    CHECK(preloader.cancel_count == expected_cancel_count);
    CHECK(preloader.commit_count == 0);
    for (const std::shared_ptr<WaitRecord>& record : records)
    {
        CHECK(record->is_canceled);
        CHECK(record->resumed_count == 0);
    }
    CHECK(first->IsFailed());
    CHECK_FALSE(first->IsDone());
    CHECK(second->IsFailed());
    CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT);
    CHECK(events.empty());
    fixture.manager.SetAssetPreloader(nullptr);
}

TEST_CASE("scene load async: a broken scene keeps the current one")
{
    BrokenKind kind = BrokenKind::NoText;
    SUBCASE("the text is missing")
    {
        kind = BrokenKind::NoText;
    }
    SUBCASE("the YAML is broken")
    {
        kind = BrokenKind::BadYaml;
    }
    SUBCASE("a GUID appears twice")
    {
        kind = BrokenKind::DuplicateGuid;
    }
    SUBCASE("the source throws")
    {
        kind = BrokenKind::SourceThrows;
    }
    const BrokenResult expected = LoadBrokenScene(kind, false);
    REQUIRE(expected.errors.size() == 1);
    REQUIRE(expected.entity_count == SCENE_A_COUNT);

    const BrokenResult actual = LoadBrokenScene(kind, true);
    CHECK(actual.errors == expected.errors);
    CHECK(actual.wait->is_failed);
    CHECK(actual.wait->message == expected.errors.front());
    CHECK(actual.is_failed);
    CHECK_FALSE(actual.is_done);
    CHECK(actual.entity_count == SCENE_A_COUNT);
    CHECK(actual.switch_count == 1);
}

TEST_CASE("scene load async: the main thread does not read the document")
{
    SceneSwitchFixture fixture;
    fixture.AddScene("A", MakeSceneYaml(SCENE_A_ENTITIES));
    fixture.AddScene("B", MakeSceneYaml(SCENE_B_ENTITIES) + std::string(BOX_INSTANCE_YAML));
    const std::shared_ptr<WorkerGate> gate = InstallGate(fixture);
    struct Counts
    {
        std::thread::id main_thread = std::this_thread::get_id();
        std::atomic<uint32_t> main = 0;
        std::atomic<uint32_t> worker = 0;
        void Count()
        {
            ++(std::this_thread::get_id() == this->main_thread ? this->main : this->worker);
        }
    };
    const auto prefab_counts = std::make_shared<Counts>();
    const auto script_counts = std::make_shared<Counts>();
    fixture.sources.prefabs = [prefab_counts](std::string_view guid) -> std::optional<std::string> {
        prefab_counts->Count();
        return guid == BOX_GUID ? std::optional<std::string>(std::string(BOX_PREFAB_YAML)) : std::nullopt;
    };
    fixture.sources.scripts = [script_counts](auto&&...) -> SDEngine::Asset::ScriptTypeSource::result_type {
        script_counts->Count();
        return {};
    };
    fixture.Start("A");
    Operation operation;
    fixture.on_stage[SIMULATION] = LoadAsyncOnce("B", operation);
    REQUIRE(RunFramesUntil(fixture, [&]() { return operation != nullptr && operation->IsDone(); }));

    CHECK(fixture.scene.GetEntityCount() == SCENE_B_COUNT + 1);
    CHECK(gate->main_reads.load() == 0);
    CHECK(prefab_counts->main.load() == 0);
    CHECK(script_counts->main.load() == 0);
    CHECK(gate->entered.load() >= 1);
    CHECK(prefab_counts->worker.load() >= 1);
}

TEST_CASE("scene load async: the start scene keeps unsaved changes")
{
    constexpr float UNSAVED_X = 5.0f;
    SceneSwitchFixture fixture;
    fixture.AddDefaultScenes();
    fixture.controller.SetState(PlayState::Stopped);
    fixture.Start("A");
    fixture.scene.FindEntity(TestGuid(101))->Get<SDEngine::Scene::Transform>().local_position.x = UNSAVED_X;
    fixture.manager.SetStartScene(SceneSwitchFixture::PathOf("A"), SDEngine::Scene::StartSceneContents::Captured);
    fixture.RunFrame();
    fixture.controller.SetState(PlayState::Playing);

    Operation operation;
    fixture.on_stage[SIMULATION] = LoadAsyncOnce("A", operation);
    REQUIRE(RunFramesUntil(fixture, [&]() { return operation != nullptr && operation->IsDone(); }));
    CHECK(fixture.manager.GetSwitchCount() == 1);
    CHECK(PositionX(fixture.scene, 101) == UNSAVED_X);
}

TEST_CASE("scene load async: a registry rescan does not disturb the worker")
{
    const SDEngine::Tests::TemporaryDirectory directory;
    const std::filesystem::path root = directory.GetPath();
    std::filesystem::create_directories(root / "Assets/Other");
    const auto write = [&root](std::string_view relative, std::string_view text) {
        SDEngine::Tests::WriteTextFile(root / relative, text);
    };
    std::string other(BOX_PREFAB_YAML);
    other.replace(other.find("\"Box\""), 5, "\"Other\"");
    write("Assets/Box.prefab", BOX_PREFAB_YAML);
    write("Assets/Box.prefab.meta", "fileFormatVersion: 2\nguid: " + std::string(BOX_GUID) + "\n");
    write("Assets/Other/Box.prefab", other);
    SDEngine::Asset::AssetRegistry registry;
    registry.Scan(root);

    SceneSwitchFixture fixture;
    fixture.AddScene("A", MakeSceneYaml(SCENE_A_ENTITIES));
    fixture.AddScene("B", MakeSceneYaml(SCENE_B_ENTITIES) + std::string(BOX_INSTANCE_YAML));
    const std::shared_ptr<WorkerGate> gate = InstallGate(fixture, true);
    fixture.sources.prefabs = SDEngine::Asset::MakePrefabTextSource(registry, root);
    const auto lookup_count = std::make_shared<std::atomic<uint32_t>>(0);
    fixture.sources.make_read_sources = [&registry, root, lookup_count, scenes = fixture.sources.scenes]() {
        const auto copy = std::make_shared<const SDEngine::Asset::AssetRegistry>(registry);
        SDEngine::Scene::SceneReadSources sources;
        sources.scenes = scenes;
        sources.prefabs = [copy, lookup_count,
                           inner = SDEngine::Asset::MakePrefabTextSource(*copy, root)](std::string_view guid) {
            ++*lookup_count;
            return inner(guid);
        };
        return sources;
    };
    fixture.Start("A");
    Operation operation;
    fixture.on_stage[SIMULATION] = LoadAsyncOnce("B", operation);
    REQUIRE(RunFramesUntil(fixture, [&]() { return gate->entered.load() == 1; }));

    // ワーカーが読む前に、GUID の指す先を別の Prefab に変える。
    std::filesystem::rename(root / "Assets/Box.prefab.meta", root / "Assets/Other/Box.prefab.meta");
    registry.Rescan();
    REQUIRE(registry.FindPath(BOX_GUID) == std::optional<std::string_view>("Assets/Other/Box.prefab"));
    ReleaseGate(*gate);
    REQUIRE(RunFramesUntil(fixture, [&]() { return operation->IsDone(); }));

    std::vector<std::string> names;
    fixture.scene.ForEach<SDEngine::Scene::EntityInfo>(
        [&names](SDEngine::Scene::Entity entity) { names.push_back(entity.Read<SDEngine::Scene::EntityInfo>().name); });
    CHECK(fixture.scene.GetEntityCount() == SCENE_B_COUNT + 1);
    CHECK(std::ranges::count(names, "Box") == 1);
    CHECK(std::ranges::count(names, "Other") == 0);
    CHECK(lookup_count->load() == 1);
}

TEST_CASE("scene load async: a steady frame does not allocate")
{
    SceneSwitchFixture fixture;
    fixture.AddDefaultScenes();
    fixture.Start("A");
    Operation operation;
    fixture.on_stage[SIMULATION] = LoadAsyncOnce("B", operation);
    REQUIRE(RunFramesUntil(fixture, [&]() { return operation != nullptr && operation->IsDone(); }));
    for (uint32_t frame = 0; frame < 10; ++frame)
    {
        fixture.RunFrame();
    }

    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    for (uint32_t frame = 0; frame < 100; ++frame)
    {
        fixture.RunFrame();
    }
    const uint64_t allocation_count = SDEngine::Tests::GetThreadAllocationCount() - before;
#ifdef NDEBUG
    CHECK(allocation_count == 0);
#else
    // Debug は、標準ライブラリの検査が確保するので、比べない。
    INFO("allocations: ", allocation_count);
#endif
}

TEST_CASE("scene load async: the preloader gets the shapes of the mesh colliders")
{
    SceneSwitchFixture fixture;
    FakePreloader preloader;
    fixture.AddDefaultScenes();
    const AssetRef mesh{.guid = TestGuid(900), .file_id = 5};
    Scene source;
    const auto entity = source.CreateEntity(TestGuid(901));
    REQUIRE(entity.has_value());
    entity->Add<SDEngine::Scene::Transform>({.local_scale = {2.0f, 3.0f, 4.0f}});
    entity->Add<SDEngine::Scene::MeshCollider>({.convex = true, .mesh = mesh});
    const auto text = SDEngine::Scene::WriteSceneYaml(source);
    REQUIRE(text.has_value());
    fixture.AddScene("Colliders", *text);
    fixture.Start("A");
    fixture.manager.SetAssetPreloader(&preloader);
    Operation operation;
    fixture.on_stage[SIMULATION] = LoadAsyncOnce("Colliders", operation);
    REQUIRE(RunFramesUntil(fixture, [&]() { return preloader.begin_count == 1; }));
    REQUIRE(preloader.shapes.size() == 1);
    CHECK(preloader.shapes[0].mesh == mesh);
    CHECK(preloader.shapes[0].is_convex);
    CHECK(preloader.shapes[0].scale == SDEngine::Vector3{2.0f, 3.0f, 4.0f});
    fixture.manager.SetAssetPreloader(nullptr);
}

TEST_CASE("scene load async: references come from every component")
{
    const AssetRef mesh{.guid = TestGuid(1), .file_id = 11};
    const AssetRef first_material{.guid = TestGuid(2), .file_id = 0};
    const AssetRef second_material{.guid = TestGuid(3), .file_id = 0};
    const AssetRef sprite{.guid = TestGuid(4), .file_id = 0};
    const Guid profile = TestGuid(5);

    Scene scene;
    SDEngine::Scene::Entity first = *scene.CreateEntity(TestGuid(901));
    first.Add(SDEngine::Scene::MeshFilter{.mesh = mesh});
    SDEngine::Scene::MeshRenderer renderer;
    renderer.enabled = false;
    renderer.materials = {first_material, AssetRef{}, second_material};
    first.Add(renderer);
    SDEngine::Scene::Entity second = *scene.CreateEntity(TestGuid(902));
    second.Add(SDEngine::Scene::MeshFilter{.mesh = mesh});
    SDEngine::Scene::Image image;
    image.sprite = sprite;
    second.Add(image);
    SDEngine::Scene::Volume volume;
    volume.profile = profile.ToString();
    second.Add(volume);

    const std::vector<AssetRef> references = SDEngine::Scene::CollectAssetReferences(scene);
    CHECK(references.size() == 5);
    for (const AssetRef& expected :
         {mesh, first_material, second_material, sprite, AssetRef{.guid = profile, .file_id = 0}})
    {
        CHECK(std::ranges::count(references, expected) == 1);
    }
    CHECK(std::ranges::count(references, AssetRef{}) == 0);
}

TEST_CASE("scene load async: a script DLL can wait for a scene")
{
    static const HMODULE module = LoadLibraryA("ScriptFixture.dll");
    REQUIRE(module != nullptr);
    constexpr std::string_view COUNTER = "FixtureSceneLoaded";
    const int32_t before = SDEngine::Scene::PlayerPrefs::GetInt(COUNTER);

    SceneSwitchFixture fixture(true);
    std::vector<SwitchEntity> rows(SCENE_A_ENTITIES.begin(), SCENE_A_ENTITIES.end());
    rows.push_back(SwitchEntity{.id = 104, .name = "FixtureLoadSceneAsync:B"});
    fixture.AddScene("A", MakeSceneYaml(rows));
    fixture.AddScene("B", MakeSceneYaml(SCENE_B_ENTITIES));
    fixture.Start("A");
    REQUIRE(RunFramesUntil(fixture, [&]() { return fixture.manager.GetSwitchCount() == 1; }));
    for (uint32_t frame = 0; frame < 5; ++frame)
    {
        fixture.RunFrame();
    }
    CHECK(fixture.scene.GetEntityCount() == SCENE_B_COUNT);
    CHECK(SDEngine::Scene::PlayerPrefs::GetInt(COUNTER) == before + 1);
    CHECK(fixture.manager.GetSwitchCount() == 1);
}
