#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include <doctest/doctest.h>

#include <Windows.h>

#include "Common/AllocationCounter.h"
#include "Scene/EntityInfo.h"
#include "Scene/Light.h"
#include "Scene/SceneLoadOperation.h"
#include "Scene/SceneLoader.h"
#include "Scene/SceneManagerTestScene.h"
#include "Scene/SunLight.h"

// 今のシーンを替える（SetActiveScene）。作るエンティティの入る先と、環境の設定の元が替わる。
namespace
{
    using SDEngine::FrameTiming;
    using SDEngine::Guid;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::EntityInfo;
    using SDEngine::Scene::Light;
    using SDEngine::Scene::LoadSceneMode;
    using SDEngine::Scene::PlayState;
    using SDEngine::Scene::RenderSettings;
    using SDEngine::Scene::Scene;
    using SDEngine::Scene::SceneInfo;
    using SDEngine::Scene::SceneLoadOperation;
    using SDEngine::Scene::SceneManager;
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

    using Operation = std::shared_ptr<SceneLoadOperation>;
    using Configure = std::function<void(Scene&)>;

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
    // 根の Box と、子の Lid。
    constexpr uint32_t BOX_COUNT = 2;

    [[nodiscard]] std::string MakeBoxPrefab()
    {
        const std::array<SwitchEntity, BOX_COUNT> entities = {{
            {.id = 4001, .name = "Box"},
            {.id = 4002, .name = "Lid", .parent = 4001},
        }};
        return MakeSceneYaml(entities);
    }

    [[nodiscard]] RenderSettings Ambient(float intensity)
    {
        RenderSettings settings;
        settings.ambient_intensity = intensity;
        return settings;
    }

    // A、B、C を一覧に足す。Instantiate が Box の Prefab を引けるようにする。
    void AddScenes(SceneSwitchFixture& fixture, const Configure& configure_a = {},
                   const RenderSettings& settings_b = Ambient(AMBIENT_B), const Configure& configure_b = {})
    {
        fixture.AddScene("A", MakeSceneYaml(SCENE_A_ENTITIES, Ambient(AMBIENT_A), configure_a));
        fixture.AddScene("B", MakeSceneYaml(SCENE_B_ENTITIES, settings_b, configure_b));
        fixture.AddScene("C", MakeSceneYaml(SCENE_C_ENTITIES, Ambient(AMBIENT_C)));
        fixture.sources.prefabs = [box = MakeBoxPrefab()](std::string_view guid) -> std::optional<std::string> {
            return guid == BOX_GUID ? std::optional<std::string>(box) : std::nullopt;
        };
    }

    // callback を Simulation で 1 回だけ呼ぶフレームを回す。
    void RunWith(SceneSwitchFixture& fixture, SceneSwitchFixture::Callback callback)
    {
        fixture.on_stage[SIMULATION] = std::move(callback);
        fixture.RunFrame();
        fixture.on_stage[SIMULATION] = nullptr;
    }

    // name を足して、作り終えたフレームまで進める。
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

    // A から始めて、B を足す。一覧は A、B。今のシーンは A。
    void StartWithB(SceneSwitchFixture& fixture)
    {
        fixture.Start("A");
        AddLoaded(fixture, "B");
        REQUIRE(fixture.scene.GetEntityCount() == SCENE_A_COUNT + SCENE_B_COUNT);
    }

    // 一覧の index 番目を閉じる依頼。行が無ければ、テストを失敗にして nullptr。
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

    // 一覧の index 番目を、今のシーンにする。行が無ければ、テストを失敗にして偽。
    bool Activate(SystemContext& context, uint32_t index)
    {
        const SceneInfo* row = context.scene_manager->GetSceneAt(index);
        if (row == nullptr)
        {
            FAIL_CHECK("一覧に行が無い: " << index);
            return false;
        }
        return context.scene_manager->SetActiveScene(context.scene, *row);
    }

    // 一覧の index 番目を閉じて、閉じ終えたフレームまで進める。
    void Close(SceneSwitchFixture& fixture, uint32_t index)
    {
        Operation operation;
        RunWith(fixture, [&](SystemContext& context) { operation = Unload(context, index); });
        REQUIRE(operation != nullptr);
        fixture.RunFrame();
        REQUIRE(operation->IsDone());
    }

    [[nodiscard]] bool Has(SceneSwitchFixture& fixture, uint32_t id)
    {
        return fixture.scene.FindEntity(TestGuid(id)).has_value();
    }

    [[nodiscard]] bool Has(SceneSwitchFixture& fixture, const Guid& guid)
    {
        return fixture.scene.FindEntity(guid).has_value();
    }

    [[nodiscard]] float AmbientOf(const Scene& scene)
    {
        return scene.GetRenderSettings().ambient_intensity;
    }

    [[nodiscard]] Guid InstantiateBox(SystemContext& context, const Guid& parent = Guid())
    {
        return context.scene.Instantiate(*Guid::Parse(BOX_GUID), {}, {}, parent);
    }

    // 今のシーンで Box を作り、一覧の index 番目を閉じると消えることを確かめる。
    void CheckBoxClosesWith(SceneSwitchFixture& fixture, uint32_t index)
    {
        Guid box;
        RunWith(fixture, [&](SystemContext& context) { box = InstantiateBox(context); });
        REQUIRE(Has(fixture, box));
        Close(fixture, index);
        CHECK_FALSE(Has(fixture, box));
    }

    // 呼んだその場で読んだ、今のシーンの名前と環境光。
    struct ActiveState
    {
        std::string name;
        float ambient = 0.0f;
    };

    [[nodiscard]] ActiveState ReadActive(const SceneManager& manager, const Scene& scene)
    {
        return ActiveState{.name = manager.GetActiveScene().name, .ambient = AmbientOf(scene)};
    }

    void CheckActive(const ActiveState& state, std::string_view name, float ambient)
    {
        CHECK(state.name == name);
        CHECK(state.ambient == doctest::Approx(ambient));
    }
}

TEST_CASE("active scene: the environment follows")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    StartWithB(fixture);

    bool has_changed = false;
    size_t event_count = 99;
    ActiveState at_b;
    RunWith(fixture, [&](SystemContext& context) {
        has_changed = Activate(context, 1);
        at_b = ReadActive(*context.scene_manager, context.scene);
        event_count = context.scene_manager->GetSceneEvents().size();
    });
    CHECK(has_changed);
    CheckActive(at_b, "B", AMBIENT_B);
    CHECK(event_count == 0);

    ActiveState at_a;
    ActiveState back_at_b;
    RunWith(fixture, [&](SystemContext& context) {
        context.scene.SetRenderSettings(Ambient(5.0f));
        CHECK(Activate(context, 0));
        at_a = ReadActive(*context.scene_manager, context.scene);
        CHECK(Activate(context, 1));
        back_at_b = ReadActive(*context.scene_manager, context.scene);
    });
    CheckActive(at_a, "A", AMBIENT_A);
    // 実行中に変えた値は、戻したときも残る。
    CheckActive(back_at_b, "B", 5.0f);
    CHECK(fixture.manager.GetSceneEvents().empty());
    CHECK(fixture.manager.GetSwitchCount() == 0);
    CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT + SCENE_B_COUNT);
}

TEST_CASE("active scene: the sun source follows the loaded copy")
{
    SceneSwitchFixture fixture;
    RenderSettings settings_b = Ambient(AMBIENT_B);
    // 暗い方を Sun Source にする。
    settings_b.sun_file_id = SDEngine::Scene::EntityFileId(TestGuid(B1));
    AddScenes(
        fixture, [](Scene& scene) { scene.FindEntity(TestGuid(A2))->Add(Light{.intensity = 10.0f}); }, settings_b,
        [](Scene& scene) {
            scene.FindEntity(TestGuid(B1))->Add(Light{.intensity = 1.0f});
            scene.FindEntity(TestGuid(B2))->Add(Light{.intensity = 2.0f});
        });
    fixture.Start("A");
    // 2 つ目の B は、GUID を付け直して読む。
    AddLoaded(fixture, "B", 2);
    REQUIRE(fixture.manager.GetSceneCount() == 3);

    bool has_changed = false;
    RunWith(fixture, [&](SystemContext& context) { has_changed = Activate(context, 2); });
    REQUIRE(has_changed);
    const std::optional<Entity> sun = SDEngine::Scene::ResolveSunLight(fixture.scene);
    REQUIRE(sun.has_value());
    CHECK(sun->Read<EntityInfo>().name == "B1");
    CHECK(sun->GetGuid() != TestGuid(B1));
}

TEST_CASE("active scene: instantiated entities follow the active scene")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    StartWithB(fixture);

    Guid before;
    Guid after;
    RunWith(fixture, [&](SystemContext& context) {
        before = InstantiateBox(context);
        CHECK(Activate(context, 1));
        after = InstantiateBox(context);
    });
    REQUIRE(fixture.scene.GetEntityCount() == SCENE_A_COUNT + SCENE_B_COUNT + 2 * BOX_COUNT);

    SUBCASE("A を閉じると、替える前に作った物が消える")
    {
        Close(fixture, 0);
        CHECK_FALSE(Has(fixture, before));
        CHECK_FALSE(Has(fixture, A1));
        CHECK(Has(fixture, after));
        CHECK(Has(fixture, B1));
        CHECK(fixture.scene.GetEntityCount() == SCENE_B_COUNT + BOX_COUNT);
    }
    SUBCASE("B を閉じると、替えたあとに作った物が消える")
    {
        Close(fixture, 1);
        CHECK_FALSE(Has(fixture, after));
        CHECK_FALSE(Has(fixture, B1));
        CHECK(Has(fixture, before));
        CHECK(Has(fixture, A1));
        CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT + BOX_COUNT);
    }
}

TEST_CASE("active scene: entities made in earlier frames stay")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    StartWithB(fixture);

    Guid box;
    RunWith(fixture, [&](SystemContext& context) { box = InstantiateBox(context); });
    RunWith(fixture, [&](SystemContext& context) { CHECK(Activate(context, 1)); });
    for (uint32_t frame = 0; frame < 3; ++frame)
    {
        fixture.RunFrame();
    }
    Close(fixture, 1);
    CHECK(Has(fixture, box));
    CHECK(fixture.manager.GetActiveScene().name == "A");
    CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT + BOX_COUNT);
}

TEST_CASE("active scene: an instantiated child goes to the parent's scene")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    StartWithB(fixture);

    Guid under_b;
    RunWith(fixture, [&](SystemContext& context) { under_b = InstantiateBox(context, TestGuid(B1)); });
    REQUIRE(Has(fixture, under_b));

    SUBCASE("親のシーンを閉じると消える")
    {
        Close(fixture, 1);
        CHECK_FALSE(Has(fixture, under_b));
        CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT);
    }
    SUBCASE("今のシーンが B でも、A の物の子は A に入る")
    {
        Guid under_a;
        RunWith(fixture, [&](SystemContext& context) {
            CHECK(Activate(context, 1));
            under_a = InstantiateBox(context, TestGuid(A2));
        });
        Close(fixture, 1);
        CHECK(Has(fixture, under_a));
        CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT + BOX_COUNT);
    }
}

TEST_CASE("active scene: a missing parent falls back to the scene at the call")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    StartWithB(fixture);
    RunWith(fixture, [](SystemContext& context) { context.scene.Destroy(TestGuid(B1)); });
    REQUIRE_FALSE(Has(fixture, B1));

    uint32_t warning_count = 0;
    const SDEngine::LogSinkHandle sink = SDEngine::AddLogSink([&warning_count](const SDEngine::LogEntry& entry) {
        warning_count += entry.level == SDEngine::LogLevel::Warning ? 1 : 0;
    });
    Guid box;
    RunWith(fixture, [&](SystemContext& context) {
        box = InstantiateBox(context, TestGuid(B1));
        CHECK(Activate(context, 1));
    });
    Close(fixture, 1);
    SDEngine::RemoveLogSink(sink);

    CHECK(warning_count == 1);
    CHECK(Has(fixture, box));
    CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT + BOX_COUNT);
}

TEST_CASE("active scene: a moved child goes with its new parent")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    StartWithB(fixture);
    Scene& scene = fixture.scene;
    REQUIRE(scene.SetParent(*scene.FindEntity(TestGuid(A1)), *scene.FindEntity(TestGuid(B1)), 0).has_value());

    SUBCASE("親のシーンを閉じると、子孫ごと消える")
    {
        Close(fixture, 1);
        CHECK_FALSE(Has(fixture, A1));
        CHECK_FALSE(Has(fixture, A3));
        CHECK(Has(fixture, A2));
        CHECK(scene.GetEntityCount() == 1);
    }
    SUBCASE("根に戻しても、元のシーンには戻らない")
    {
        scene.MoveToRoot(*scene.FindEntity(TestGuid(A1)), 0);
        Close(fixture, 1);
        CHECK_FALSE(Has(fixture, A1));
        CHECK_FALSE(Has(fixture, A3));
        CHECK(Has(fixture, A2));
        CHECK(scene.GetEntityCount() == 1);
    }
    SUBCASE("元のシーンを閉じても残る")
    {
        Close(fixture, 0);
        CHECK_FALSE(Has(fixture, A2));
        for (const uint32_t id : {A1, A3, B1, B2})
        {
            CAPTURE(id);
            CHECK(Has(fixture, id));
        }
        CHECK(scene.GetEntityCount() == 4);
    }
}

TEST_CASE("active scene: a kept child of a scene is no longer kept")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    StartWithB(fixture);
    RunWith(fixture, [](SystemContext& context) {
        context.scene_manager->DontDestroyOnLoad(*context.scene.FindEntity(TestGuid(A1)));
    });
    Scene& scene = fixture.scene;
    REQUIRE(scene.SetParent(*scene.FindEntity(TestGuid(A1)), *scene.FindEntity(TestGuid(B1)), 0).has_value());

    Close(fixture, 1);
    CHECK_FALSE(Has(fixture, A1));
    CHECK_FALSE(Has(fixture, A3));
    CHECK(Has(fixture, A2));
    CHECK(scene.GetEntityCount() == 1);
}

TEST_CASE("active scene: closing it activates the first remaining scene")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    StartWithB(fixture);
    AddLoaded(fixture, "C");
    REQUIRE(fixture.manager.GetSceneCount() == 3);

    Operation operation;
    ActiveState at_call;
    SUBCASE("最後のシーンを今のシーンにして閉じると、先頭の A になる")
    {
        RunWith(fixture, [&](SystemContext& context) {
            CHECK(Activate(context, 2));
            operation = Unload(context, 2);
            at_call = ReadActive(*context.scene_manager, context.scene);
        });
        REQUIRE(operation != nullptr);
        CheckActive(at_call, "A", AMBIENT_A);
        fixture.RunFrame();
        CheckActive(ReadActive(fixture.manager, fixture.scene), "A", AMBIENT_A);
        REQUIRE(fixture.manager.GetSceneCount() == 2);
        CheckBoxClosesWith(fixture, 0);
    }
    SUBCASE("先頭の A を閉じると、次の B になる")
    {
        RunWith(fixture, [&](SystemContext& context) {
            operation = Unload(context, 0);
            at_call = ReadActive(*context.scene_manager, context.scene);
        });
        REQUIRE(operation != nullptr);
        CheckActive(at_call, "B", AMBIENT_B);
        fixture.RunFrame();
        CheckActive(ReadActive(fixture.manager, fixture.scene), "B", AMBIENT_B);
        REQUIRE(fixture.manager.GetSceneCount() == 2);
        CheckBoxClosesWith(fixture, 0);
    }
    SUBCASE("今のシーンでない A を閉じても替わらず、B を閉じると C になる")
    {
        RunWith(fixture, [&](SystemContext& context) {
            CHECK(Activate(context, 1));
            operation = Unload(context, 0);
            at_call = ReadActive(*context.scene_manager, context.scene);
        });
        REQUIRE(operation != nullptr);
        CheckActive(at_call, "B", AMBIENT_B);
        fixture.RunFrame();
        CheckActive(ReadActive(fixture.manager, fixture.scene), "B", AMBIENT_B);
        REQUIRE(fixture.manager.GetSceneCount() == 2);

        RunWith(fixture, [&](SystemContext& context) {
            operation = Unload(context, 0);
            at_call = ReadActive(*context.scene_manager, context.scene);
        });
        REQUIRE(operation != nullptr);
        CheckActive(at_call, "C", AMBIENT_C);
        fixture.RunFrame();
        CheckActive(ReadActive(fixture.manager, fixture.scene), "C", AMBIENT_C);
        REQUIRE(fixture.manager.GetSceneCount() == 1);

        // 最後の 1 つは閉じられないので、A を足してから C を閉じる。
        AddLoaded(fixture, "A");
        REQUIRE(fixture.manager.GetSceneCount() == 2);
        CheckActive(ReadActive(fixture.manager, fixture.scene), "C", AMBIENT_C);
        CheckBoxClosesWith(fixture, 0);
    }
}

TEST_CASE("active scene: a closing scene cannot be chosen")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    StartWithB(fixture);

    SceneLogCapture log;
    Operation operation;
    bool has_changed = true;
    ActiveState at_call;
    uint32_t made = 0;
    SUBCASE("今のシーンを閉じる依頼のあと")
    {
        RunWith(fixture, [&](SystemContext& context) {
            operation = Unload(context, 0);
            static_cast<void>(InstantiateBox(context));
            has_changed = Activate(context, 0);
            static_cast<void>(InstantiateBox(context));
            at_call = ReadActive(*context.scene_manager, context.scene);
        });
        made = 2;
    }
    SUBCASE("今のシーンでないシーンを閉じる依頼のあと")
    {
        RunWith(fixture, [&](SystemContext& context) {
            CHECK(Activate(context, 1));
            operation = Unload(context, 0);
            has_changed = Activate(context, 0);
            static_cast<void>(InstantiateBox(context));
            at_call = ReadActive(*context.scene_manager, context.scene);
        });
        made = 1;
    }
    REQUIRE(operation != nullptr);
    CHECK_FALSE(has_changed);
    CheckActive(at_call, "B", AMBIENT_B);

    fixture.RunFrame();
    CHECK(operation->IsDone());
    CHECK_FALSE(Has(fixture, A1));
    // 閉じる依頼のあとに作った物は、A に入らない。
    CHECK(fixture.scene.GetEntityCount() == SCENE_B_COUNT + made * BOX_COUNT);
    CheckActive(ReadActive(fixture.manager, fixture.scene), "B", AMBIENT_B);
    CHECK(log.warnings.empty());
    CHECK(log.errors.empty());
}

TEST_CASE("active scene: choosing the active scene again returns false")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    StartWithB(fixture);

    SUBCASE("A のまま、A に替える")
    {
        bool has_changed = true;
        RunWith(fixture, [&](SystemContext& context) {
            context.scene.SetRenderSettings(Ambient(5.0f));
            has_changed = Activate(context, 0);
        });
        CHECK_FALSE(has_changed);
        CheckActive(ReadActive(fixture.manager, fixture.scene), "A", 5.0f);
    }
    SUBCASE("B に 2 回替える")
    {
        bool first = false;
        bool second = true;
        RunWith(fixture, [&](SystemContext& context) {
            context.scene.SetRenderSettings(Ambient(5.0f));
            first = Activate(context, 1);
            second = Activate(context, 1);
        });
        CHECK(first);
        CHECK_FALSE(second);
        CheckActive(ReadActive(fixture.manager, fixture.scene), "B", AMBIENT_B);
    }
}

TEST_CASE("active scene: a loading scene is not chosen after closing")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    StartWithB(fixture);

    Operation closing;
    Operation held;
    RunWith(fixture, [&](SystemContext& context) {
        closing = Unload(context, 0);
        held = context.scene_manager->LoadSceneAsync("C", ADDITIVE);
        if (held != nullptr)
        {
            held->SetSceneActivationAllowed(false);
        }
    });
    REQUIRE(closing != nullptr);
    REQUIRE(held != nullptr);
    CheckActive(ReadActive(fixture.manager, fixture.scene), "B", AMBIENT_B);
    REQUIRE(RunFramesUntil(fixture, [&]() { return closing->IsDone() && held->GetProgress() >= READY; }));
    for (uint32_t frame = 0; frame < 5; ++frame)
    {
        fixture.RunFrame();
        CheckActive(ReadActive(fixture.manager, fixture.scene), "B", AMBIENT_B);
    }
    CHECK_FALSE(Has(fixture, A1));
    CHECK_FALSE(Has(fixture, C1));

    held->SetSceneActivationAllowed(true);
    REQUIRE(RunFramesUntil(fixture, [&]() { return held->IsDone(); }));
    CHECK(Has(fixture, C1));
    CheckActive(ReadActive(fixture.manager, fixture.scene), "B", AMBIENT_B);
    fixture.RunFrame();
    CheckActive(ReadActive(fixture.manager, fixture.scene), "B", AMBIENT_B);
}

TEST_CASE("active scene: a scene that is not loaded returns false")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    StartWithB(fixture);

    bool has_changed = true;
    Guid box;
    SUBCASE("LoadSceneAsync で足す途中")
    {
        Operation held;
        RunWith(fixture, [&](SystemContext& context) {
            held = context.scene_manager->LoadSceneAsync("C", ADDITIVE);
            if (held != nullptr)
            {
                held->SetSceneActivationAllowed(false);
            }
            has_changed = Activate(context, 2);
        });
        REQUIRE(held != nullptr);
        CHECK_FALSE(has_changed);
        REQUIRE(RunFramesUntil(fixture, [&]() { return held->GetProgress() >= READY; }));
        has_changed = true;
        RunWith(fixture, [&](SystemContext& context) {
            has_changed = Activate(context, 2);
            box = InstantiateBox(context);
        });
        CHECK_FALSE(has_changed);
        CheckActive(ReadActive(fixture.manager, fixture.scene), "A", AMBIENT_A);

        held->SetSceneActivationAllowed(true);
        REQUIRE(RunFramesUntil(fixture, [&]() { return held->IsDone(); }));
        // 読み終えたあとなら替えられる。
        bool has_changed_loaded = false;
        RunWith(fixture, [&](SystemContext& context) {
            has_changed_loaded = Activate(context, 2);
            CHECK(Activate(context, 0));
        });
        CHECK(has_changed_loaded);
    }
    SUBCASE("LoadScene で足したフレーム")
    {
        RunWith(fixture, [&](SystemContext& context) {
            context.scene_manager->LoadScene("C", ADDITIVE);
            has_changed = Activate(context, 2);
            box = InstantiateBox(context);
        });
        CHECK_FALSE(has_changed);
        CheckActive(ReadActive(fixture.manager, fixture.scene), "A", AMBIENT_A);
        fixture.RunFrame();
    }
    SUBCASE("閉じたあとのシーン")
    {
        const SceneInfo closed = *fixture.manager.GetSceneAt(1);
        Close(fixture, 1);
        RunWith(fixture, [&](SystemContext& context) {
            has_changed = context.scene_manager->SetActiveScene(context.scene, closed);
            box = InstantiateBox(context);
        });
        CHECK_FALSE(has_changed);
        CheckActive(ReadActive(fixture.manager, fixture.scene), "A", AMBIENT_A);
        AddLoaded(fixture, "C");
    }
    CheckActive(ReadActive(fixture.manager, fixture.scene), "A", AMBIENT_A);
    REQUIRE(Has(fixture, C1));
    REQUIRE(Has(fixture, box));
    // 作った物は A に入っている。
    Close(fixture, 0);
    CHECK_FALSE(Has(fixture, box));
    CHECK(Has(fixture, C1));
}

TEST_CASE("active scene: not playing returns false with a warning")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    StartWithB(fixture);
    // 停止すると、一覧は始めのシーンだけに戻る。B の行は、先に写しておく。
    const SceneInfo scene_b = *fixture.manager.GetSceneAt(1);
    fixture.controller.SetState(PlayState::Stopped);
    fixture.RunFrame();

    SceneLogCapture log;
    bool has_changed = true;
    fixture.on_always = [&](SystemContext& context) {
        has_changed = context.scene_manager->SetActiveScene(context.scene, scene_b);
    };
    fixture.RunFrame();
    fixture.on_always = nullptr;

    CHECK_FALSE(has_changed);
    CHECK(log.warnings.size() == 1);
    CheckActive(ReadActive(fixture.manager, fixture.scene), "A", AMBIENT_A);
    CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT + SCENE_B_COUNT);
}

TEST_CASE("active scene: a single load forgets the choice")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    StartWithB(fixture);

    RunWith(fixture, [](SystemContext& context) {
        CHECK(Activate(context, 1));
        context.scene_manager->LoadScene("C");
    });
    fixture.RunFrame();
    REQUIRE(fixture.manager.GetSceneCount() == 1);
    CheckActive(ReadActive(fixture.manager, fixture.scene), "C", AMBIENT_C);
    CHECK(fixture.scene.GetEntityCount() == SCENE_C_COUNT);

    Guid box;
    RunWith(fixture, [&](SystemContext& context) {
        box = InstantiateBox(context);
        context.scene_manager->LoadScene("A");
    });
    REQUIRE(Has(fixture, box));
    fixture.RunFrame();
    CHECK_FALSE(Has(fixture, box));
    CHECK(fixture.scene.GetEntityCount() == SCENE_A_COUNT);
    CheckActive(ReadActive(fixture.manager, fixture.scene), "A", AMBIENT_A);
}

TEST_CASE("active scene: a steady frame does not allocate")
{
    SceneSwitchFixture fixture;
    AddScenes(fixture);
    StartWithB(fixture);
    bool has_changed = false;
    RunWith(fixture, [&](SystemContext& context) { has_changed = Activate(context, 1); });
    REQUIRE(has_changed);
    for (uint32_t frame = 0; frame < 10; ++frame)
    {
        fixture.RunFrame();
    }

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
#endif
    CHECK(fixture.manager.GetActiveScene().name == "B");
}

TEST_CASE("active scene: a script DLL can choose the scene")
{
    REQUIRE(LoadLibraryA("ScriptFixture.dll") != nullptr);
    SceneSwitchFixture fixture(true);
    AddScenes(fixture,
              [](Scene& scene) { scene.FindEntity(TestGuid(A2))->Get<EntityInfo>().name = "FixtureActivateScene:B"; });
    fixture.Start("A");
    fixture.RunFrame();
    CHECK(fixture.manager.GetActiveScene().name == "A");

    AddLoaded(fixture, "B");
    fixture.RunFrame();
    CHECK(fixture.manager.GetActiveScene().name == "B");
    CHECK(AmbientOf(fixture.scene) == doctest::Approx(AMBIENT_B));
}
