#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

#include <doctest/doctest.h>

#include <Windows.h>

#include "Asset/AssetRegistry.h"
#include "Asset/BuiltinAssets.h"
#include "Asset/PhysicsManagerFile.h"
#include "Common/AllocationCounter.h"
#include "Core/Async.h"
#include "Core/TaskVoid.h"
#include "EditorLink/UiSceneFixture.h"
#include "Physics/PhysicsWorld.h"
#include "Runtime/ModelLibrary.h"
#include "Runtime/RenderExtractSystem.h"
#include "Runtime/ScriptTimeOfDayFields.h"
#include "Scene/Camera.h"
#include "Scene/CameraBrain.h"
#include "Scene/Light.h"
#include "Scene/MeshFilter.h"
#include "Scene/MeshRenderer.h"
#include "Scene/NamedFieldAccess.h"
#include "Scene/Physics/BoxCollider.h"
#include "Scene/Physics/CharacterControl.h"
#include "Scene/Physics/CharacterController.h"
#include "Scene/Physics/PhysicsScene.h"
#include "Scene/Physics/PhysicsTestScene.h"
#include "Scene/Physics/Rigidbody.h"
#include "Scene/Physics/RigidbodyControl.h"
#include "Scene/PlayInput.h"
#include "Scene/SceneManagerTestScene.h"
#include "Scene/SceneWriter.h"
#include "Scene/UI/Button.h"
#include "Scene/UI/InputField.h"
#include "Scene/UI/InputFieldState.h"
#include "Scene/UI/ScrollRect.h"
#include "Scene/UI/ScrollRectState.h"
#include "Scene/UI/SelectableState.h"
#include "Scene/VirtualCamera.h"
#include "TimeOfDay.h"
#include "TimeOfDayMath.h"

// シーンを切り替えたときの、ほかの機能の状態の扱い。
namespace
{
    using SDEngine::FrameTiming;
    using SDEngine::Vector3;
    using SDEngine::Scene::BoxCollider;
    using SDEngine::Scene::Rigidbody;
    using SDEngine::Scene::RigidbodyInterpolation;
    using SDEngine::Scene::Scene;
    using SDEngine::Scene::SystemContext;
    using SDEngine::Tests::MakeSceneYaml;
    using SDEngine::Tests::PHYSICS_STEP_SECONDS;
    using SDEngine::Tests::SCENE_A_COUNT;
    using SDEngine::Tests::SCENE_A_ENTITIES;
    using SDEngine::Tests::SCENE_B_COUNT;
    using SDEngine::Tests::SCENE_B_ENTITIES;
    using SDEngine::Tests::SceneSwitchFixture;
    using SDEngine::Tests::TestGuid;

    constexpr size_t SIMULATION = static_cast<size_t>(FrameTiming::Simulation);
    constexpr float TOLERANCE = 0.0001f;

    // 最初の 1 回だけ、name のシーンへの切り替えを頼む関数。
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

    // id のエンティティに、大きさ 1 の Box Collider と Rigidbody を足す。
    void AddBody(Scene& scene, uint32_t id, const Rigidbody& rigidbody)
    {
        const auto entity = scene.FindEntity(TestGuid(id));
        REQUIRE(entity.has_value());
        entity->Add(BoxCollider{});
        entity->Add(rigidbody);
    }

    // 物理のシステムを回す。0.02 秒ちょうどの 1 フレームは、1 刻みになる。
    struct PhysicsSwitchFixture
    {
        PhysicsSwitchFixture() : test(true)
        {
            this->test.delta_seconds = PHYSICS_STEP_SECONDS;
        }

        [[nodiscard]] SDEngine::Physics::PhysicsWorld& World()
        {
            REQUIRE(this->test.scene.GetPhysicsScene() != nullptr);
            return this->test.scene.GetPhysicsScene()->GetWorld();
        }

        [[nodiscard]] SDEngine::Physics::BodyId Body(uint32_t id)
        {
            const auto body = this->test.scene.GetPhysicsScene()->FindBody(TestGuid(id));
            REQUIRE(body.has_value());
            return *body;
        }

        SceneSwitchFixture test;
    };

    SDEngine::TaskVoid WaitThreeTimes(std::shared_ptr<uint32_t> resumed)
    {
        for (uint32_t index = 0; index < 3; ++index)
        {
            co_await SDEngine::Async::WaitForTiming(FrameTiming::Simulation);
            ++*resumed;
        }
    }
}

TEST_CASE("scene switch: clocks and input are kept")
{
    // 切り替える回と切り替えない回で、同じフレームを回す。
    const auto run = [](bool switches, bool& is_down, bool& was_pressed) {
        SceneSwitchFixture fixture;
        fixture.AddDefaultScenes();
        fixture.Start("A");
        fixture.runner->GetGameClock().SetTimeScale(0.5f);
        SDEngine::Scene::PlayInput input;
        input.down.Set('W', true);
        fixture.play_input = &input;
        uint32_t frame = 0;
        fixture.on_stage[SIMULATION] = [&](SystemContext& context) {
            if (frame == 0 && switches)
            {
                context.scene_manager->LoadScene("B");
            }
            if (frame == 1)
            {
                is_down = context.play_input->IsKeyDown('W');
                was_pressed = context.play_input->WasKeyPressed('W');
            }
            ++frame;
        };
        fixture.RunFrame();
        fixture.RunFrame();
        CHECK(fixture.manager.GetActiveScene().name == (switches ? "B" : "A"));
        CHECK(fixture.runner->GetGameClock().GetTimeScale() == 0.5f);
        return fixture.runner->GetFixedStepClock().GetAccumulatedSeconds();
    };
    bool is_down = false;
    bool was_pressed = true;
    bool is_down_without = false;
    bool was_pressed_without = true;
    const float accumulated = run(true, is_down, was_pressed);
    const float accumulated_without = run(false, is_down_without, was_pressed_without);

    CHECK(accumulated > 0.0f);
    CHECK(accumulated == accumulated_without);
    CHECK(is_down);
    CHECK_FALSE(was_pressed);
}

TEST_CASE("scene switch: queued forces are dropped")
{
    bool has_body = true;
    SUBCASE("体があるとき")
    {
    }
    SUBCASE("体がまだ無いとき")
    {
        has_body = false;
    }
    PhysicsSwitchFixture fixture;
    fixture.test.AddScene("A", MakeSceneYaml(SCENE_A_ENTITIES, {}, [](Scene& scene) {
                              AddBody(scene, 101, {.use_gravity = false});
                              AddBody(scene, 102, {.use_gravity = false, .is_kinematic = true});
                          }));
    fixture.test.Start("A");
    if (has_body)
    {
        fixture.test.RunFrame();
    }
    // 刻みの無いフレームで頼む。
    fixture.test.delta_seconds = 0.004f;
    fixture.test.on_stage[SIMULATION] = [is_done = false](SystemContext& context) mutable {
        if (is_done)
        {
            return;
        }
        is_done = true;
        SDEngine::Scene::RigidbodyControl(context.scene, *context.scene.FindEntity(TestGuid(101)))
            .AddForce({10.0f, 0.0f, 0.0f}, SDEngine::Scene::ForceMode::Impulse);
        SDEngine::Scene::RigidbodyControl(context.scene, *context.scene.FindEntity(TestGuid(102)))
            .MovePosition({5.0f, 0.0f, 0.0f});
        context.scene_manager->LoadScene("A");
    };
    fixture.test.RunFrame();
    fixture.test.delta_seconds = PHYSICS_STEP_SECONDS;
    fixture.test.RunFrame();
    REQUIRE(fixture.test.manager.GetSwitchCount() == 1);
    CHECK(fixture.World().GetBodyVelocity(fixture.Body(101)).linear == Vector3{});
    CHECK(fixture.World().GetBodyVelocity(fixture.Body(102)).linear == Vector3{});
    CHECK(fixture.World().GetBodyPose(fixture.Body(102)).position == Vector3{2.0f, 0.0f, 0.0f});
}

TEST_CASE("scene switch: bodies are rebuilt and gravity is kept")
{
    PhysicsSwitchFixture fixture;
    fixture.test.AddScene("A", MakeSceneYaml(SCENE_A_ENTITIES, {}, [](Scene& scene) { AddBody(scene, 101, {}); }));
    fixture.test.Start("A");
    SDEngine::Asset::PhysicsManagerSettings settings;
    settings.gravity = {0.0f, -3.0f, 0.0f};
    fixture.test.runner->SetPhysicsSettings(settings);

    fixture.test.RunFrame();
    const uint32_t body_count = fixture.World().GetBodyCount();
    REQUIRE(body_count == 1);
    fixture.World().SetBodyVelocity(fixture.Body(101), {.linear = {5.0f, 0.0f, 0.0f}});
    fixture.test.on_stage[SIMULATION] = LoadOnce("A");
    fixture.test.RunFrame();
    REQUIRE(fixture.World().GetBodyVelocity(fixture.Body(101)).linear.x > 4.0f);

    // 切り替えたフレームに、新しい体で 1 刻み進む。
    fixture.test.RunFrame();
    REQUIRE(fixture.test.manager.GetSwitchCount() == 1);
    CHECK(fixture.World().GetBodyCount() == body_count);
    const Vector3 velocity = fixture.World().GetBodyVelocity(fixture.Body(101)).linear;
    CHECK(velocity.x == 0.0f);
    CHECK(std::abs(velocity.y - (-3.0f * PHYSICS_STEP_SECONDS)) <= TOLERANCE);
}

TEST_CASE("scene switch: contacts start again")
{
    // 添字は PhysicsEventType（Enter、Stay、Exit）。
    struct Counts
    {
        std::array<size_t, 3> collisions{};
        std::array<size_t, 3> triggers{};
    };
    const auto count = [](Scene& scene) {
        Counts counts;
        for (const SDEngine::Scene::CollisionEvent& event : SDEngine::Scene::GetCollisionEvents(scene))
        {
            ++counts.collisions[static_cast<size_t>(event.type)];
        }
        for (const SDEngine::Scene::TriggerEvent& event : SDEngine::Scene::GetTriggerEvents(scene))
        {
            ++counts.triggers[static_cast<size_t>(event.type)];
        }
        return counts;
    };
    const std::array<size_t, 3> none{};
    std::string target = "A";
    SUBCASE("同じシーンを読み直す")
    {
    }
    SUBCASE("体の無いシーンへ移る")
    {
        target = "B";
    }
    PhysicsSwitchFixture fixture;
    // 101 の箱に 103 の箱が載る。102 の Trigger は、101 と 103 の両方に重なる。
    fixture.test.AddScene("A", MakeSceneYaml(SCENE_A_ENTITIES, {}, [](Scene& scene) {
                              scene.FindEntity(TestGuid(101))->Add(BoxCollider{});
                              AddBody(scene, 103, {.angular_damping = 0.0f, .use_gravity = false});
                              BoxCollider trigger;
                              trigger.is_trigger = true;
                              trigger.size = {1.2f, 1.2f, 1.2f};
                              scene.FindEntity(TestGuid(102))->Add(trigger);
                              scene.FindEntity(TestGuid(102))->Add(Rigidbody{.use_gravity = false});
                          }));
    fixture.test.AddScene("B", MakeSceneYaml(SCENE_B_ENTITIES));
    fixture.test.Start("A");
    Counts initial;
    Counts frame;
    bool loads = false;
    fixture.test.on_stage[static_cast<size_t>(FrameTiming::Initialization)] = [&](SystemContext& context) {
        initial = count(context.scene);
    };
    fixture.test.on_stage[SIMULATION] = [&](SystemContext& context) {
        frame = count(context.scene);
        if (loads)
        {
            loads = false;
            context.scene_manager->LoadScene(target);
        }
    };
    fixture.test.RunFrame();
    REQUIRE(frame.collisions == std::array<size_t, 3>{1, 0, 0});
    REQUIRE(frame.triggers == std::array<size_t, 3>{2, 2, 0});
    loads = true;
    fixture.test.RunFrame();
    REQUIRE(frame.collisions == std::array<size_t, 3>{0, 1, 0});

    // 切り替えたフレームに、新しい体で 1 刻み進む。刻む前に読む一覧は、空。
    fixture.test.RunFrame();
    REQUIRE(fixture.test.manager.GetSwitchCount() == 1);
    CHECK(initial.collisions == none);
    CHECK(initial.triggers == none);
    if (target == "B")
    {
        CHECK(frame.collisions == none);
        CHECK(frame.triggers == none);
        return;
    }
    CHECK(frame.collisions == std::array<size_t, 3>{1, 0, 0});
    CHECK(frame.triggers == std::array<size_t, 3>{2, 2, 0});
    fixture.test.RunFrame();
    CHECK(frame.collisions == std::array<size_t, 3>{0, 1, 0});
    CHECK(frame.triggers == std::array<size_t, 3>{0, 2, 0});
}

TEST_CASE("scene switch: interpolation does not write an old pose")
{
    PhysicsSwitchFixture fixture;
    fixture.test.AddScene("A", MakeSceneYaml(SCENE_A_ENTITIES, {}, [](Scene& scene) {
                              AddBody(scene, 101,
                                      {.use_gravity = false, .interpolate = RigidbodyInterpolation::Interpolate});
                          }));
    fixture.test.Start("A");

    fixture.test.RunFrame();
    // 1 刻みで 1 m 動く速さ。
    fixture.World().SetBodyVelocity(fixture.Body(101), {.linear = {1.0f / PHYSICS_STEP_SECONDS, 0.0f, 0.0f}});
    fixture.test.on_stage[SIMULATION] = LoadOnce("A");
    fixture.test.RunFrame();
    REQUIRE(std::abs(fixture.World().GetBodyPose(fixture.Body(101)).position.x - 2.0f) <= 0.01f);

    // 刻みの無いフレーム。補間だけが動く。
    fixture.test.delta_seconds = 0.004f;
    fixture.test.RunFrame();
    REQUIRE(fixture.test.manager.GetSwitchCount() == 1);
    CHECK(fixture.test.PositionOf(101) == SCENE_A_ENTITIES[0].position);
}

TEST_CASE("scene switch: a warning is given again")
{
    SDEngine::Tests::PhysicsLogCapture log;
    PhysicsSwitchFixture fixture;
    fixture.test.AddScene(
        "A", MakeSceneYaml(SCENE_A_ENTITIES, {}, [](Scene& scene) { AddBody(scene, 102, {.mass = 0.0f}); }));
    fixture.test.Start("A");
    fixture.test.on_stage[SIMULATION] = LoadOnce("A");

    fixture.test.RunFrame();
    CHECK(log.Count("A2 の Rigidbody を使わない", "質量が 0 以下") == 1);
    fixture.test.RunFrame();
    REQUIRE(fixture.test.manager.GetSwitchCount() == 1);
    fixture.test.RunFrame();
    CHECK(log.Count("A2 の Rigidbody を使わない", "質量が 0 以下") == 2);
}

TEST_CASE("scene switch: running tasks continue")
{
    SceneSwitchFixture fixture;
    fixture.AddDefaultScenes();
    fixture.Start("A");
    const auto resumed = std::make_shared<uint32_t>(0);
    WaitThreeTimes(resumed).Forget();
    fixture.on_stage[SIMULATION] = LoadOnce("B");

    fixture.RunFrame();
    CHECK(*resumed == 1);
    fixture.RunFrame();
    REQUIRE(fixture.manager.GetSwitchCount() == 1);
    CHECK(*resumed == 2);
    fixture.RunFrame();
    CHECK(*resumed == 3);
}

TEST_CASE("scene switch: one hundred switches do not grow")
{
    PhysicsSwitchFixture fixture;
    fixture.test.AddScene("A", MakeSceneYaml(SCENE_A_ENTITIES, {}, [](Scene& scene) {
                              AddBody(scene, 101, {});
                              AddBody(scene, 102, {});
                          }));
    fixture.test.AddScene("B", MakeSceneYaml(SCENE_B_ENTITIES, {}, [](Scene& scene) { AddBody(scene, 201, {}); }));
    fixture.test.Start("A");
    fixture.test.on_stage[SIMULATION] = [](SystemContext& context) {
        context.scene_manager->LoadScene(context.scene_manager->GetActiveScene().name == "A" ? "B" : "A");
    };

    fixture.test.RunFrame();
    for (uint32_t index = 0; index < 100; ++index)
    {
        CAPTURE(index);
        fixture.test.RunFrame();
        const bool is_b = index % 2 == 0;
        REQUIRE(fixture.test.manager.GetActiveScene().name == (is_b ? "B" : "A"));
        CHECK(fixture.test.scene.GetEntityCount() == (is_b ? SCENE_B_COUNT : SCENE_A_COUNT));
        CHECK(fixture.World().GetBodyCount() == (is_b ? 1u : 2u));
    }
    CHECK(fixture.test.manager.GetSwitchCount() == 100);
}

TEST_CASE("scene switch: a steady frame does not allocate")
{
    SceneSwitchFixture fixture;
    fixture.AddDefaultScenes();
    fixture.Start("A");
    fixture.on_stage[SIMULATION] = LoadOnce("B");
    for (uint32_t frame = 0; frame < 12; ++frame)
    {
        fixture.RunFrame();
    }
    REQUIRE(fixture.manager.GetSwitchCount() == 1);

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
    CHECK(fixture.manager.GetSwitchCount() == 1);
#endif
}

TEST_CASE("scene switch: a script DLL can call LoadScene")
{
    REQUIRE(LoadLibraryA("ScriptFixture.dll") != nullptr);
    SceneSwitchFixture fixture(true);
    fixture.AddScene("A", MakeSceneYaml(SCENE_A_ENTITIES, {}, [](Scene& scene) {
                         scene.FindEntity(TestGuid(102))->Get<SDEngine::Scene::EntityInfo>().name =
                             "FixtureLoadScene:B";
                     }));
    fixture.AddScene("B", MakeSceneYaml(SCENE_B_ENTITIES));
    fixture.Start("A");

    fixture.RunFrame();
    CHECK(fixture.manager.GetActiveScene().name == "A");
    fixture.RunFrame();
    CHECK(fixture.manager.GetActiveScene().name == "B");
    CHECK(fixture.scene.GetEntityCount() == SCENE_B_COUNT);
}

TEST_CASE("scene switch: extraction drops the previous frame")
{
    // A と B に、同じ GUID のカメラ（301）とメッシュ（302）を置く。位置だけが違う。
    const auto make_scene = [](float x) {
        const std::array<SDEngine::Tests::SwitchEntity, 2> rows = {{
            {.id = 301, .name = "Camera", .position = {x, 1.0f, -4.0f}},
            {.id = 302, .name = "Cube", .position = {x, 0.0f, 0.0f}},
        }};
        return MakeSceneYaml(rows, {}, [](Scene& scene) {
            scene.FindEntity(TestGuid(301))->Add(SDEngine::Scene::Camera{});
            SDEngine::AssetRef cube{.guid = SDEngine::Asset::BuiltinAssets::GetGuid().GetGuid()};
            for (const auto& asset : SDEngine::Asset::BuiltinAssets::GetAssets())
            {
                if (asset.kind == SDEngine::Asset::BuiltinAssetKind::Mesh && asset.name == "Cube")
                {
                    cube.file_id = asset.file_id;
                }
            }
            const auto mesh = scene.FindEntity(TestGuid(302));
            mesh->Add(SDEngine::Scene::MeshFilter{.mesh = cube});
            mesh->Add(SDEngine::Scene::MeshRenderer{.enabled = true});
        });
    };
    SDEngine::Asset::AssetRegistry registry;
    SDEngine::ModelLibrary models(registry, std::filesystem::path());
    SDEngine::RenderExtractContext& extract = SDEngine::GetRenderExtractContext();
    extract.models = &models;
    {
        SceneSwitchFixture fixture(true);
        fixture.AddScene("A", make_scene(0.0f));
        fixture.AddScene("B", make_scene(3.0f));
        fixture.Start("A");
        fixture.on_stage[SIMULATION] = LoadOnce("B");
        const auto is_same_world = [&extract]() {
            REQUIRE(extract.scene.meshes.size() == 1);
            return std::memcmp(&extract.scene.meshes[0].world, &extract.scene.meshes[0].previous_world,
                               sizeof(SDEngine::Matrix4x4)) == 0;
        };

        fixture.RunFrame();
        REQUIRE(extract.scene.camera.has_value());

        // 切り替えたフレーム。GUID が同じでも、A の値を前のフレームとして渡さない。
        fixture.RunFrame();
        REQUIRE(fixture.manager.GetActiveScene().name == "B");
        REQUIRE(extract.scene.camera.has_value());
        CHECK_FALSE(extract.scene.camera->previous_camera.has_value());
        CHECK(is_same_world());

        // 次のフレームからは、B の中の動きを渡す。
        fixture.on_stage[SIMULATION] = [](SystemContext& context) {
            context.scene.FindEntity(TestGuid(302))->Get<SDEngine::Scene::Transform>().local_position.x += 1.0f;
        };
        fixture.RunFrame();
        CHECK(extract.scene.camera->previous_camera.has_value());
        CHECK_FALSE(is_same_world());
    }
    extract.models = nullptr;
    extract.scene = {};
}

TEST_CASE("scene switch: a camera blend is dropped")
{
    using SDEngine::Scene::CameraBrain;
    using SDEngine::Scene::Transform;
    using SDEngine::Scene::VirtualCamera;
    // A と B の Brain のカメラは、同じ GUID（401）。ブレンドの状態を GUID で残すと、B でも続く。
    const auto add_brain = [](Scene& scene) {
        const auto camera = scene.FindEntity(TestGuid(401));
        camera->Add(SDEngine::Scene::Camera{});
        camera->Add(
            CameraBrain{.default_blend_style = SDEngine::Scene::CameraBlendStyle::Linear, .default_blend_time = 2.0f});
    };
    const std::array<SDEngine::Tests::SwitchEntity, 3> rows_a = {{
        {.id = 401, .name = "Brain", .position = {9.0f, 9.0f, 9.0f}},
        {.id = 402, .name = "First", .position = {0.0f, 0.0f, 0.0f}},
        {.id = 403, .name = "Second", .position = {1.0f, 0.0f, 0.0f}},
    }};
    const std::array<SDEngine::Tests::SwitchEntity, 2> rows_b = {{
        {.id = 401, .name = "Brain", .position = {9.0f, 9.0f, 9.0f}},
        {.id = 404, .name = "Only", .position = {7.0f, 8.0f, 9.0f}},
    }};
    SceneSwitchFixture fixture(true);
    fixture.delta_seconds = 0.5f;
    fixture.AddScene("A", MakeSceneYaml(rows_a, {}, [&add_brain](Scene& scene) {
                         add_brain(scene);
                         scene.FindEntity(TestGuid(402))->Add(VirtualCamera{.priority = 10});
                         scene.FindEntity(TestGuid(403))->Add(VirtualCamera{.priority = 0});
                     }));
    fixture.AddScene("B", MakeSceneYaml(rows_b, {}, [&add_brain](Scene& scene) {
                         add_brain(scene);
                         scene.FindEntity(TestGuid(404))->Add(VirtualCamera{.priority = 10});
                     }));
    fixture.Start("A");
    fixture.RunFrame();

    // 2 秒のブレンドを始め、0.5 秒進める。
    fixture.scene.FindEntity(TestGuid(403))->Get<VirtualCamera>().priority = 20;
    fixture.RunFrame();
    fixture.on_stage[SIMULATION] = LoadOnce("B");
    fixture.RunFrame();
    const float blended_x = fixture.PositionOf(401).x;
    REQUIRE(blended_x > 0.0f);
    REQUIRE(blended_x < 1.0f);

    fixture.RunFrame();
    REQUIRE(fixture.manager.GetActiveScene().name == "B");
    const Vector3 position = fixture.PositionOf(401);
    CHECK(position.x == doctest::Approx(7.0f).epsilon(TOLERANCE));
    CHECK(position.y == doctest::Approx(8.0f).epsilon(TOLERANCE));
    CHECK(position.z == doctest::Approx(9.0f).epsilon(TOLERANCE));
}

TEST_CASE("scene switch: pressed, dragged and focused parts are released")
{
    using SDEngine::InputEvent;
    using SDEngine::InputEventType;
    SUBCASE("button")
    {
        // 画面は 400 × 300。中央に 100 × 100 の Button。読み直すと、同じ GUID の Button ができる。
        SDEngine::Tests::UiSceneFixture ui;
        const auto canvas = ui.MakeCanvas();
        auto button = ui.MakeRect(canvas, {.anchor_min = {0.0f, 0.0f},
                                           .anchor_max = {0.0f, 0.0f},
                                           .anchored_position = {200.0f, 150.0f},
                                           .size_delta = {100.0f, 100.0f}});
        button.Add(SDEngine::Scene::Image{});
        SDEngine::Scene::Button settings;
        settings.target_graphic = {button.GetGuid()};
        button.Add(settings);
        const SDEngine::Guid button_guid = button.GetGuid();
        const auto text = SDEngine::Scene::WriteSceneYaml(ui.scene);
        REQUIRE(text.has_value());

        SceneSwitchFixture fixture(true);
        fixture.AddScene("A", *text);
        fixture.Start("A");
        fixture.scene.SetUiScreenSize({400, 300});
        SDEngine::Scene::PlayInput input;
        fixture.play_input = &input;
        input.collector.Collect(std::initializer_list<InputEvent>{
            {.type = InputEventType::FocusGained}, {.type = InputEventType::MouseMove, .x = 10.0f, .y = 10.0f}});
        fixture.RunFrame();

        // Button を押したまま、同じシーンを読み直す。
        input.collector.Collect(std::initializer_list<InputEvent>{
            {.type = InputEventType::MouseMove, .x = 200.0f, .y = 150.0f},
            {.type = InputEventType::MouseDown, .button = SDEngine::MouseButton::Left}});
        fixture.on_stage[SIMULATION] = LoadOnce("A");
        fixture.RunFrame();
        REQUIRE(input.ui_pointer.pressed_selectable == button_guid);

        fixture.RunFrame();
        REQUIRE(fixture.manager.GetSwitchCount() == 1);
        CHECK(input.ui_pointer.pressed_selectable == SDEngine::Guid{});

        // 作り直した Button の上で離しても、押したことにならない。
        input.collector.Collect(std::initializer_list<InputEvent>{
            {.type = InputEventType::MouseUp, .button = SDEngine::MouseButton::Left}});
        fixture.RunFrame();
        const auto rebuilt = fixture.scene.FindEntity(button_guid);
        REQUIRE(rebuilt.has_value());
        CHECK_FALSE(SDEngine::Scene::WasClicked(*rebuilt));
        CHECK(input.ui_pointer.pressed_selectable == SDEngine::Guid{});
    }
    SUBCASE("scroll rect")
    {
        // Scroll Rect をドラッグしたまま、同じシーンを読み直す。
        SDEngine::Tests::UiSceneFixture ui;
        const auto scroll = ui.MakeImage(ui.MakeCanvas(), {.size_delta = {200.0f, 200.0f}});
        const auto content = ui.MakeImage(scroll, {.size_delta = {200.0f, 600.0f}});
        scroll.Add(SDEngine::Scene::ScrollRect{.content = {content.GetGuid()}});
        const auto text = SDEngine::Scene::WriteSceneYaml(ui.scene);
        REQUIRE(text.has_value());

        SceneSwitchFixture fixture(true);
        fixture.AddScene("A", *text);
        fixture.Start("A");
        fixture.scene.SetUiScreenSize({400, 300});
        SDEngine::Scene::PlayInput input;
        fixture.play_input = &input;
        const auto move_to = [&](float y) {
            input.collector.Collect(
                std::initializer_list<InputEvent>{{.type = InputEventType::MouseMove, .x = 200.0f, .y = y}});
            fixture.RunFrame();
        };
        const auto read_state = [&]() -> const SDEngine::Scene::ScrollRectState& {
            const auto entity = fixture.scene.FindEntity(scroll.GetGuid());
            REQUIRE(entity.has_value());
            return entity->Read<SDEngine::Scene::ScrollRectState>();
        };
        input.collector.Collect(std::initializer_list<InputEvent>{{.type = InputEventType::FocusGained}});
        move_to(150.0f);
        input.collector.Collect(std::initializer_list<InputEvent>{
            {.type = InputEventType::MouseDown, .button = SDEngine::MouseButton::Left}});
        fixture.RunFrame();
        move_to(140.0f);
        fixture.on_stage[SIMULATION] = LoadOnce("A");
        move_to(120.0f);
        REQUIRE(read_state().is_dragging);
        REQUIRE(read_state().offset.y > 0.0f);

        // 左は押したまま。作り直した Scroll Rect は、動かしても続きをしない。
        for (const float y : {120.0f, 90.0f})
        {
            move_to(y);
            REQUIRE(fixture.manager.GetSwitchCount() == 1);
            CHECK_FALSE(read_state().is_pressed);
            CHECK_FALSE(read_state().is_dragging);
            CHECK(read_state().offset == SDEngine::Vector2{});
        }
    }
    SUBCASE("input field")
    {
        // 画面は 400 × 300。中央に 200 × 30 の Input Field。読み直すと、同じ GUID の Input Field ができる。
        SDEngine::Tests::UiSceneFixture ui;
        const auto canvas = ui.MakeCanvas();
        auto field = ui.MakeImage(canvas, {.anchor_min = {0.0f, 0.0f},
                                           .anchor_max = {0.0f, 0.0f},
                                           .anchored_position = {200.0f, 150.0f},
                                           .size_delta = {200.0f, 30.0f}});
        SDEngine::Scene::InputField settings;
        settings.target_graphic = {field.GetGuid()};
        settings.text = "abc";
        field.Add(settings);
        const SDEngine::Guid field_guid = field.GetGuid();
        const auto text = SDEngine::Scene::WriteSceneYaml(ui.scene);
        REQUIRE(text.has_value());

        SceneSwitchFixture fixture(true);
        fixture.AddScene("A", *text);
        fixture.Start("A");
        fixture.scene.SetUiScreenSize({400, 300});
        SDEngine::Scene::PlayInput input;
        fixture.play_input = &input;
        input.collector.Collect(std::initializer_list<InputEvent>{
            {.type = InputEventType::FocusGained}, {.type = InputEventType::MouseMove, .x = 10.0f, .y = 10.0f}});
        fixture.RunFrame();

        // 押して入力を始めたフレームに、同じシーンを読み直す。
        input.collector.Collect(std::initializer_list<InputEvent>{
            {.type = InputEventType::MouseMove, .x = 200.0f, .y = 150.0f},
            {.type = InputEventType::MouseDown, .button = SDEngine::MouseButton::Left}});
        fixture.on_stage[SIMULATION] = LoadOnce("A");
        fixture.RunFrame();
        REQUIRE(input.ui_keyboard.focused == field_guid);

        // GUID だけで入力が続いているとみなす実装では、B が隠れたままになる。
        input.collector.Collect(std::initializer_list<InputEvent>{{.type = InputEventType::KeyDown, .key = 'B'}});
        fixture.RunFrame();
        REQUIRE(fixture.manager.GetSwitchCount() == 1);
        CHECK(input.ui_keyboard.focused == SDEngine::Guid{});
        CHECK(input.pressed.Test('B'));
        const auto rebuilt = fixture.scene.FindEntity(field_guid);
        REQUIRE(rebuilt.has_value());
        CHECK_FALSE(SDEngine::Scene::IsEditing(*rebuilt));
        CHECK_FALSE(SDEngine::Scene::WasSubmitted(*rebuilt));
    }
}

TEST_CASE("scene switch: a fixed time of day applies to the next scene")
{
    using SDEngine::Scene::TimeOfDay;
    // シーンは Time Of Day を .h の GUID で指す。プロジェクトの GUID の表の代わりに、同じ対応を渡す。
    static constexpr std::string_view HEADER_GUID = "237f44e07dc94f0ea40f31ba6a3b0b00";
    const auto make_scene = [](float time) {
        Scene scene;
        auto light = *scene.CreateEntity(TestGuid(501));
        light.Add(SDEngine::Scene::Transform{});
        SDEngine::Scene::Light data;
        data.type = SDEngine::Scene::LightType::Directional;
        light.Add(data);
        TimeOfDay clock;
        clock.time = time;
        clock.day_length = 10.0f;
        clock.sun_source = SDEngine::EntityRef{light.GetGuid()};
        scene.CreateEntity(TestGuid(502))->Add(clock);
        const auto text = SDEngine::Scene::WriteSceneYaml(scene, [](std::string_view type_name) {
            return type_name == "TimeOfDay" ? std::optional<std::string>(HEADER_GUID) : std::nullopt;
        });
        REQUIRE(text.has_value());
        return *text;
    };
    constexpr float FIXED_TIME = 0.25f;

    SceneSwitchFixture fixture(true);
    fixture.sources.scripts = [](std::string_view guid) {
        return guid == HEADER_GUID ? std::optional<std::string>("TimeOfDay") : std::nullopt;
    };
    fixture.AddScene("A", make_scene(0.6f));
    fixture.AddScene("B", make_scene(0.8f));
    fixture.Start("A");
    SDEngine::Scene::SetFixedFloatField(fixture.scene, SDEngine::TimeOfDayFields::COMPONENT,
                                        SDEngine::TimeOfDayFields::TIME, FIXED_TIME);
    fixture.on_stage[SIMULATION] = LoadOnce("B");
    fixture.RunFrame();
    REQUIRE(fixture.scene.FindEntity(TestGuid(502))->Read<TimeOfDay>().time == doctest::Approx(FIXED_TIME));

    const SDEngine::Float3 sun = SDEngine::Scene::ComputeSunDirection(FIXED_TIME, TimeOfDay{}.orbit_tilt);
    for (int frame = 0; frame < 3; ++frame)
    {
        CAPTURE(frame);
        fixture.RunFrame();
        REQUIRE(fixture.manager.GetActiveScene().name == "B");
        CHECK(fixture.scene.FindEntity(TestGuid(502))->Read<TimeOfDay>().time == doctest::Approx(FIXED_TIME));
        // ライトの +Z は、太陽の向きの逆を向く。
        const SDEngine::Quaternion q =
            fixture.scene.FindEntity(TestGuid(501))->Read<SDEngine::Scene::Transform>().local_rotation;
        const SDEngine::Float3 forward = {2.0f * (q.x * q.z + q.w * q.y), 2.0f * (q.y * q.z - q.w * q.x),
                                          1.0f - 2.0f * (q.x * q.x + q.y * q.y)};
        CHECK(std::abs(forward.x + sun.x) <= TOLERANCE);
        CHECK(std::abs(forward.y + sun.y) <= TOLERANCE);
        CHECK(std::abs(forward.z + sun.z) <= TOLERANCE);
    }
}

TEST_CASE("scene switch: a character starts again")
{
    using SDEngine::Scene::CharacterControl;
    using SDEngine::Scene::CharacterController;
    PhysicsSwitchFixture fixture;
    // A1 は (1, 0, 0)。A2 の床の上の面を、A1 の足元の 0.02 下に置く。1 回目の SimpleMove では、まだ着かない。
    fixture.test.AddScene("A", MakeSceneYaml(SCENE_A_ENTITIES, {}, [](Scene& scene) {
                              scene.FindEntity(TestGuid(101))->Add(CharacterController{});
                              BoxCollider floor;
                              floor.center = {-1.0f, -1.6f, 0.0f};
                              floor.size = {20.0f, 1.0f, 20.0f};
                              scene.FindEntity(TestGuid(102))->Add(floor);
                          }));
    fixture.test.Start("A");
    const auto control = [&](Scene& scene) { return CharacterControl(scene, *scene.FindEntity(TestGuid(101))); };

    // 1 回の SimpleMove で落ちた量を返す。
    float fall = 0.0f;
    const SceneSwitchFixture::Callback simple_move = [&](SystemContext& context) {
        const float before = fixture.test.PositionOf(101).y;
        static_cast<void>(control(context.scene).SimpleMove({0.0f, 0.0f, 0.0f}));
        fall = before - fixture.test.PositionOf(101).y;
    };
    fixture.test.on_stage[SIMULATION] = simple_move;
    fixture.test.RunFrame();
    const float first_fall = fall;
    REQUIRE(first_fall > 0.0f);
    for (int frame = 1; frame < 10; ++frame)
    {
        fixture.test.RunFrame();
    }
    REQUIRE(control(fixture.test.scene).IsGrounded());
    REQUIRE_FALSE(control(fixture.test.scene).GetHits().empty());
    const uint32_t body_count = fixture.World().GetBodyCount();

    fixture.test.on_stage[SIMULATION] = LoadOnce("A");
    fixture.test.RunFrame();
    bool was_grounded = true;
    bool had_hits = true;
    fixture.test.on_stage[SIMULATION] = [&](SystemContext& context) {
        // 読み直したシーンでは、Move の前に、印も一覧も残らない。
        was_grounded = control(context.scene).IsGrounded();
        had_hits = !control(context.scene).GetHits().empty();
        simple_move(context);
    };
    fixture.test.RunFrame();
    REQUIRE(fixture.test.manager.GetSwitchCount() == 1);
    CHECK_FALSE(was_grounded);
    CHECK_FALSE(had_hits);
    // 縦の速さを残さない。初めてのシーンと同じだけ落ちる。
    CHECK(std::abs(fall - first_fall) <= TOLERANCE);
    CHECK(fixture.World().GetBodyCount() == body_count);
}
