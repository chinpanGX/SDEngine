#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Asset/PhysicsManagerFile.h"
#include "Core/Reflection/ClassId.h"
#include "Core/Reflection/Reflect.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/AnimatorPlaybackState.h"
#include "Scene/ComponentRegistration.h"
#include "Scene/EntityInfo.h"
#include "Scene/Hierarchy.h"
#include "Scene/Light.h"
#include "Scene/Physics/PhysicsScene.h"
#include "Scene/Physics/PhysicsTestScene.h"
#include "Scene/Physics/Rigidbody.h"
#include "Scene/Physics/RigidbodyControl.h"
#include "Scene/SceneManagerTestScene.h"
#include "Scene/SceneMembership.h"
#include "Scene/SkinnedMeshRenderer.h"
#include "Scene/SunLight.h"
#include "Scene/VirtualCamera.h"

// 構造体と、構造体の並びの中に、エンティティの参照を持つ部品。
struct KeepTestSlot
{
    SDEngine::EntityRef target;
    int32_t count = 0;
};

struct KeepTestSlots
{
    KeepTestSlot single;
    std::vector<KeepTestSlot> slots;
};

SDENGINE_STRUCT(KeepTestSlot, SDENGINE_FIELD(target), SDENGINE_FIELD(count))
SDENGINE_COMPONENT(KeepTestSlots, "Test", SDEngine::ClassId::Script, SDENGINE_FIELD(single), SDENGINE_FIELD(slots))

// シーンを切り替えても残すエンティティ。
namespace
{
    using SDEngine::EntityRef;
    using SDEngine::FrameTiming;
    using SDEngine::Guid;
    using SDEngine::Vector3;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::EntityInfo;
    using SDEngine::Scene::Light;
    using SDEngine::Scene::Parent;
    using SDEngine::Scene::PlayState;
    using SDEngine::Scene::RenderSettings;
    using SDEngine::Scene::Scene;
    using SDEngine::Scene::SceneMembership;
    using SDEngine::Scene::SkinnedMeshRenderer;
    using SDEngine::Scene::SystemContext;
    using SDEngine::Scene::Transform;
    using SDEngine::Scene::VirtualCamera;
    using SDEngine::Tests::MakeSceneYaml;
    using SDEngine::Tests::SCENE_B_COUNT;
    using SDEngine::Tests::SCENE_B_ENTITIES;
    using SDEngine::Tests::SceneSwitchFixture;
    using SDEngine::Tests::SwitchEntity;
    using SDEngine::Tests::TestGuid;

    constexpr size_t SIMULATION = static_cast<size_t>(FrameTiming::Simulation);
    constexpr uint32_t PLAYER = 3001;
    constexpr uint32_t WEAPON = 3002;
    constexpr uint32_t DOOR = 3003;
    constexpr uint32_t SUN = 3004;
    constexpr uint32_t SCENE_COUNT = 3;
    // Player と Weapon。
    constexpr uint32_t KEPT_COUNT = 2;
    const std::array<SwitchEntity, SCENE_COUNT> DONT_DESTROY_ENTITIES = {{
        {.id = PLAYER, .name = "Player", .position = {1.0f, 0.0f, 0.0f}},
        {.id = WEAPON, .name = "Weapon", .position = {0.0f, 1.0f, 0.0f}, .parent = PLAYER},
        {.id = DOOR, .name = "Door", .position = {0.0f, 0.0f, 5.0f}},
    }};

    // configure は、書く前に部品やエンティティを足す。
    std::string MakeDontDestroySceneA(const RenderSettings& settings = {},
                                      const std::function<void(Scene&)>& configure = {})
    {
        return MakeSceneYaml(DONT_DESTROY_ENTITIES, settings, [&configure](Scene& scene) {
            scene.FindEntity(TestGuid(DOOR))->Add(VirtualCamera{.tracking_target = EntityRef{TestGuid(PLAYER)}});
            if (configure)
            {
                configure(scene);
            }
        });
    }

    constexpr std::string_view BOX_GUID = "aaaaaaaaaaaaaaaabbbbbbbbbbbbbbbb";
    constexpr std::string_view BROKEN_GUID = "ccccccccccccccccdddddddddddddddd";
    constexpr uint32_t BOX_COUNT = 2;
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

    // 根の Box と、Box を追う子の Lid。
    std::string MakeBoxPrefab()
    {
        const std::array<SwitchEntity, BOX_COUNT> entities = {{
            {.id = 4001, .name = "Box"},
            {.id = 4002, .name = "Lid", .parent = 4001},
        }};
        return MakeSceneYaml(entities, {}, [](Scene& scene) {
            scene.FindEntity(TestGuid(4002))->Add(VirtualCamera{.tracking_target = EntityRef{TestGuid(4001)}});
        });
    }

    // 警告とエラーのログを、分類に関わらず集める。
    class LogCapture
    {
      public:
        LogCapture()
        {
            this->handle = SDEngine::AddLogSink([this](const SDEngine::LogEntry& entry) {
                if (entry.level == SDEngine::LogLevel::Warning)
                {
                    this->warnings.push_back(entry.message);
                }
                else if (entry.level == SDEngine::LogLevel::Error)
                {
                    this->errors.push_back(entry.message);
                }
            });
        }

        ~LogCapture()
        {
            SDEngine::RemoveLogSink(this->handle);
        }

        LogCapture(const LogCapture&) = delete;
        LogCapture& operator=(const LogCapture&) = delete;

        std::vector<std::string> warnings;
        std::vector<std::string> errors;

      private:
        SDEngine::LogSinkHandle handle = 0;
    };

    // A を読んで再生を始め、1 フレーム回したところから始める。
    struct KeepFixture
    {
        explicit KeepFixture(std::string scene_a = MakeDontDestroySceneA(), bool uses_registered_systems = false)
            : test(uses_registered_systems)
        {
            this->test.AddScene("A", std::move(scene_a));
            this->test.AddScene("B", MakeSceneYaml(SCENE_B_ENTITIES));
            this->test.sources.prefabs = [box = MakeBoxPrefab()](std::string_view guid) -> std::optional<std::string> {
                if (guid == BOX_GUID)
                {
                    return box;
                }
                if (guid == BROKEN_GUID)
                {
                    std::string broken = box;
                    constexpr std::string_view POSITION = "m_LocalPosition: {x: ";
                    const size_t found = broken.find(POSITION);
                    REQUIRE(found != std::string::npos);
                    return broken.insert(found + POSITION.size(), "bad");
                }
                return std::nullopt;
            };
            this->test.delta_seconds = SDEngine::Tests::PHYSICS_STEP_SECONDS;
            this->test.Start("A");
            this->test.RunFrame();
        }

        [[nodiscard]] Entity Get(uint32_t id)
        {
            const auto entity = this->test.scene.FindEntity(TestGuid(id));
            REQUIRE(entity.has_value());
            return *entity;
        }

        [[nodiscard]] bool IsAlive(uint32_t id)
        {
            return this->test.scene.FindEntity(TestGuid(id)).has_value();
        }

        void Keep(uint32_t id)
        {
            this->test.manager.DontDestroyOnLoad(this->Get(id));
        }

        void SwitchTo(std::string_view name)
        {
            const uint32_t before = this->test.manager.GetSwitchCount();
            this->test.manager.LoadScene(name);
            this->test.RunFrame();
            REQUIRE(this->test.manager.GetSwitchCount() == before + 1);
        }

        SceneSwitchFixture test;
    };

    std::vector<Entity> FindByName(Scene& scene, std::string_view name)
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

    // name のエンティティは 2 つで、一方は old_guid。もう一方を返す。
    Entity FindReloaded(Scene& scene, std::string_view name, const Guid& old_guid)
    {
        const std::vector<Entity> found = FindByName(scene, name);
        REQUIRE(found.size() == 2);
        REQUIRE((found[0].GetGuid() == old_guid) != (found[1].GetGuid() == old_guid));
        return found[0].GetGuid() == old_guid ? found[1] : found[0];
    }

    // A で Player を残し、B、A、A の順に切り替える。切り替えるたびの、全部の GUID。
    std::vector<Guid> RunOrder(SceneSwitchFixture& test, Scene& scene)
    {
        REQUIRE(SDEngine::Scene::LoadSceneYaml(scene, test.texts.at(SceneSwitchFixture::PathOf("A"))).has_value());
        test.manager.BeginFrame(scene, {.run_play_only = true, .restarts_play = true});
        test.manager.DontDestroyOnLoad(*scene.FindEntity(TestGuid(PLAYER)));
        std::vector<Guid> guids;
        for (const std::string_view name : {"B", "A", "A"})
        {
            test.manager.LoadScene(name);
            test.manager.BeginFrame(scene, {.run_play_only = true});
            std::vector<Guid> current;
            scene.ForEach<EntityInfo>([&current](Entity entity) { current.push_back(entity.GetGuid()); });
            CHECK(current.size() == KEPT_COUNT + (name == "B" ? SCENE_B_COUNT : SCENE_COUNT));
            guids.insert(guids.end(), current.begin(), current.end());
            std::ranges::sort(current);
            CHECK(std::ranges::adjacent_find(current) == current.end());
        }
        return guids;
    }
}

TEST_CASE("dont destroy on load: values and runtime state survive")
{
    KeepFixture fixture;
    fixture.Get(PLAYER).Get<Transform>().local_position = {7.0f, 0.0f, 0.0f};
    fixture.Get(PLAYER).Add(SDEngine::Scene::AnimatorPlaybackState{.position = 3.5, .played_clip = 2});
    fixture.Keep(PLAYER);
    fixture.SwitchTo("B");

    CHECK(fixture.Get(PLAYER).Read<Transform>().local_position == Vector3{7.0f, 0.0f, 0.0f});
    REQUIRE(fixture.Get(PLAYER).Has<SDEngine::Scene::AnimatorPlaybackState>());
    const auto& state = fixture.Get(PLAYER).Read<SDEngine::Scene::AnimatorPlaybackState>();
    CHECK(state.position == 3.5);
    CHECK(state.played_clip == 2);
    CHECK(fixture.Get(WEAPON).Read<Parent>().parent == TestGuid(PLAYER));
    CHECK_FALSE(fixture.IsAlive(DOOR));
    CHECK(fixture.test.scene.GetEntityCount() == KEPT_COUNT + SCENE_B_COUNT);
}

TEST_CASE("dont destroy on load: a child only warns")
{
    KeepFixture fixture;
    const LogCapture log;
    fixture.Keep(WEAPON);
    REQUIRE(log.warnings.size() == 1);
    CHECK(log.warnings[0].contains("Weapon"));
    CHECK(log.warnings[0].contains("根でない"));
    fixture.SwitchTo("B");
    CHECK(log.warnings.size() == 1);
    CHECK_FALSE(fixture.IsAlive(PLAYER));
    CHECK_FALSE(fixture.IsAlive(WEAPON));
}

TEST_CASE("dont destroy on load: membership follows the parent")
{
    KeepFixture fixture;
    Scene& scene = fixture.test.scene;
    fixture.Keep(PLAYER);
    SUBCASE("a former child of a kept entity stays with its own child")
    {
        const Entity handle = *scene.CreateEntity(TestGuid(3010));
        REQUIRE(scene.SetParent(handle, fixture.Get(DOOR), 0).has_value());
        REQUIRE(scene.SetParent(fixture.Get(DOOR), fixture.Get(PLAYER), 0).has_value());
        scene.MoveToRoot(fixture.Get(DOOR), 0);
        fixture.SwitchTo("B");
        CHECK(fixture.IsAlive(DOOR));
        CHECK(fixture.IsAlive(3010));
        CHECK(scene.GetEntityCount() == KEPT_COUNT + 2 + SCENE_B_COUNT);
    }
    SUBCASE("a kept child goes away with its new parent")
    {
        REQUIRE(scene.SetParent(fixture.Get(WEAPON), fixture.Get(DOOR), 0).has_value());
        fixture.SwitchTo("B");
        CHECK(fixture.IsAlive(PLAYER));
        CHECK_FALSE(fixture.IsAlive(WEAPON));
        CHECK_FALSE(fixture.IsAlive(DOOR));
    }
}

TEST_CASE("dont destroy on load: entities made at run time")
{
    KeepFixture fixture;
    Scene& scene = fixture.test.scene;
    Guid parent;
    SUBCASE("a root is kept in the next frame")
    {
    }
    SUBCASE("a child of a kept entity is kept")
    {
        fixture.Keep(PLAYER);
        parent = TestGuid(PLAYER);
    }
    const Guid box = scene.Instantiate(*Guid::Parse(BOX_GUID), {}, {}, parent);
    fixture.test.RunFrame();
    REQUIRE(scene.FindEntity(box).has_value());
    if (parent == Guid())
    {
        fixture.test.manager.DontDestroyOnLoad(*scene.FindEntity(box));
    }
    fixture.SwitchTo("B");
    CHECK(scene.FindEntity(box).has_value());
    CHECK(scene.GetEntityCount() == BOX_COUNT + SCENE_B_COUNT + (parent == Guid() ? 0 : KEPT_COUNT));
}

TEST_CASE("dont destroy on load: instantiate and load in one frame")
{
    bool loads_first = false;
    SUBCASE("the load is last")
    {
    }
    SUBCASE("the load is first")
    {
        loads_first = true;
    }
    KeepFixture fixture;
    const LogCapture log;
    Guid box;
    fixture.test.on_stage[SIMULATION] = [&](SystemContext& context) {
        if (loads_first)
        {
            context.scene_manager->LoadScene("B");
        }
        box = context.scene.Instantiate(*Guid::Parse(BOX_GUID), {}, {}, Guid());
        context.scene_manager->DontDestroyOnLoad(box);
        if (!loads_first)
        {
            context.scene_manager->LoadScene("B");
        }
    };
    fixture.test.RunFrame();
    fixture.test.on_stage[SIMULATION] = {};
    const std::vector<Entity> lids = FindByName(fixture.test.scene, "Lid");
    REQUIRE(lids.size() == 1);
    const Guid lid = lids[0].GetGuid();

    fixture.test.RunFrame();
    CHECK(fixture.test.manager.GetActiveScene().name == "B");
    CHECK(fixture.test.scene.FindEntity(box).has_value());
    CHECK(fixture.test.scene.FindEntity(lid).has_value());
    CHECK(fixture.test.scene.GetEntityCount() == BOX_COUNT + SCENE_B_COUNT);
    CHECK(log.warnings.empty());
    CHECK(log.errors.empty());
}

TEST_CASE("dont destroy on load: a pending guid that is not a live root")
{
    KeepFixture fixture;
    Scene& scene = fixture.test.scene;
    const LogCapture log;
    size_t warning_count = 0;
    size_t error_count = 0;
    SUBCASE("the entity is a child")
    {
        fixture.test.manager.DontDestroyOnLoad(scene.Instantiate(*Guid::Parse(BOX_GUID), {}, {}, TestGuid(DOOR)));
        warning_count = 1;
    }
    SUBCASE("the entity was destroyed")
    {
        const Guid box = scene.Instantiate(*Guid::Parse(BOX_GUID), {}, {}, Guid());
        fixture.test.manager.DontDestroyOnLoad(box);
        scene.Destroy(box);
    }
    SUBCASE("the prefab is broken")
    {
        fixture.test.manager.DontDestroyOnLoad(scene.Instantiate(*Guid::Parse(BROKEN_GUID), {}, {}, Guid()));
        error_count = 1;
    }
    scene.FlushEntityCommands(fixture.test.sources.prefabs);
    fixture.SwitchTo("B");
    CHECK(log.warnings.size() == warning_count);
    CHECK(log.errors.size() == error_count);
    CHECK(scene.GetEntityCount() == SCENE_B_COUNT);
}

TEST_CASE("dont destroy on load: a pending guid is marked while the game is paused")
{
    KeepFixture fixture;
    const LogCapture log;
    fixture.test.manager.DontDestroyOnLoad(TestGuid(PLAYER));
    fixture.test.controller.SetState(PlayState::Paused);
    fixture.test.RunFrame();
    CHECK(fixture.Get(WEAPON).Has<SceneMembership>());
    CHECK(log.warnings.empty());
}

TEST_CASE("dont destroy on load: references to destroyed entities become empty")
{
    KeepFixture fixture;
    const EntityRef player{TestGuid(PLAYER)};
    const EntityRef weapon{TestGuid(WEAPON)};
    const EntityRef door{TestGuid(DOOR)};
    fixture.Get(PLAYER).Add(VirtualCamera{.tracking_target = door});
    fixture.Get(WEAPON).Add(VirtualCamera{.look_at_target = player});
    fixture.Get(PLAYER).Add(SkinnedMeshRenderer{.bones = {door, weapon}});
    fixture.Get(WEAPON).Add(KeepTestSlots{.single = {.target = door, .count = 1},
                                          .slots = {{.target = player, .count = 2}, {.target = door, .count = 3}}});
    fixture.Keep(PLAYER);
    SUBCASE("through another scene")
    {
        fixture.SwitchTo("B");
        fixture.SwitchTo("A");
    }
    SUBCASE("by reloading the scene")
    {
        fixture.SwitchTo("A");
    }

    CHECK(fixture.IsAlive(DOOR));
    CHECK(fixture.Get(PLAYER).Read<VirtualCamera>().tracking_target == EntityRef{});
    CHECK(fixture.Get(WEAPON).Read<VirtualCamera>().look_at_target == player);
    CHECK(fixture.Get(PLAYER).Read<SkinnedMeshRenderer>().bones == std::vector<EntityRef>{EntityRef{}, weapon});
    const KeepTestSlots& slots = fixture.Get(WEAPON).Read<KeepTestSlots>();
    CHECK(slots.single.target == EntityRef{});
    CHECK(slots.single.count == 1);
    REQUIRE(slots.slots.size() == 2);
    CHECK(slots.slots[0].target == player);
    CHECK(slots.slots[1].target == EntityRef{});
    CHECK(slots.slots[1].count == 3);
}

TEST_CASE("dont destroy on load: reloading the scene makes two")
{
    KeepFixture fixture;
    fixture.Keep(PLAYER);
    fixture.Get(PLAYER).Get<Transform>().local_position = {7.0f, 0.0f, 0.0f};
    fixture.SwitchTo("A");

    Scene& scene = fixture.test.scene;
    CHECK(scene.GetEntityCount() == KEPT_COUNT + SCENE_COUNT);
    const Entity player = FindReloaded(scene, "Player", TestGuid(PLAYER));
    const Entity weapon = FindReloaded(scene, "Weapon", TestGuid(WEAPON));
    CHECK(fixture.Get(PLAYER).Read<Transform>().local_position == Vector3{7.0f, 0.0f, 0.0f});
    CHECK(player.Read<Transform>().local_position == Vector3{1.0f, 0.0f, 0.0f});
    CHECK(weapon.Read<Parent>().parent == player.GetGuid());
    CHECK(fixture.Get(WEAPON).Read<Parent>().parent == TestGuid(PLAYER));
}

TEST_CASE("dont destroy on load: references point to the reloaded entity")
{
    SUBCASE("a reference in the scene")
    {
        KeepFixture fixture;
        fixture.Keep(PLAYER);
        fixture.SwitchTo("A");
        const Entity player = FindReloaded(fixture.test.scene, "Player", TestGuid(PLAYER));
        CHECK(fixture.Get(DOOR).Read<VirtualCamera>().tracking_target == EntityRef{player.GetGuid()});
    }
    SUBCASE("a reference in a prefab instance")
    {
        KeepFixture fixture(MakeDontDestroySceneA() + std::string(BOX_INSTANCE_YAML));
        Scene& scene = fixture.test.scene;
        const std::vector<Entity> boxes = FindByName(scene, "Box");
        const std::vector<Entity> lids = FindByName(scene, "Lid");
        REQUIRE(boxes.size() == 1);
        REQUIRE(lids.size() == 1);
        const Guid old_box = boxes[0].GetGuid();
        const Guid old_lid = lids[0].GetGuid();
        fixture.test.manager.DontDestroyOnLoad(boxes[0]);
        fixture.SwitchTo("A");

        const Entity box = FindReloaded(scene, "Box", old_box);
        const Entity lid = FindReloaded(scene, "Lid", old_lid);
        CHECK(lid.Read<Parent>().parent == box.GetGuid());
        CHECK(lid.Read<VirtualCamera>().tracking_target == EntityRef{box.GetGuid()});
        CHECK(scene.FindEntity(old_lid)->Read<VirtualCamera>().tracking_target == EntityRef{old_box});
    }
}

TEST_CASE("dont destroy on load: the sun source follows the new guid")
{
    KeepFixture fixture(MakeDontDestroySceneA(
        RenderSettings{.sun_file_id = SDEngine::Scene::EntityFileId(TestGuid(SUN))}, [](Scene& scene) {
            const Entity sun = *scene.CreateEntity(TestGuid(SUN));
            sun.Add(EntityInfo{.name = "Sun"});
            sun.Add(Transform{});
            sun.Add(Light{.type = SDEngine::Scene::LightType::Directional, .intensity = 1.0f});
        }));
    fixture.Keep(SUN);
    fixture.SwitchTo("A");
    Scene& scene = fixture.test.scene;
    const Guid reloaded = FindReloaded(scene, "Sun", TestGuid(SUN)).GetGuid();
    for (const float intensity : {1.0f, 100.0f})
    {
        CAPTURE(intensity);
        fixture.Get(SUN).Get<Light>().intensity = intensity;
        const auto sun = SDEngine::Scene::ResolveSunLight(scene);
        REQUIRE(sun.has_value());
        CHECK(sun->GetGuid() == reloaded);
    }
}

TEST_CASE("dont destroy on load: the same order gives the same guids")
{
    const auto run = []() {
        KeepFixture fixture;
        Scene scene;
        return RunOrder(fixture.test, scene);
    };
    const std::vector<Guid> first = run();
    CHECK(first == run());
}

TEST_CASE("dont destroy on load: restarting play restarts the count")
{
    KeepFixture fixture;
    std::vector<Guid> first;
    {
        Scene scene;
        first = RunOrder(fixture.test, scene);
        fixture.test.manager.BeginFrame(scene, {});
    }
    Scene scene;
    CHECK(first == RunOrder(fixture.test, scene));
}

TEST_CASE("dont destroy on load: queued commands survive a switch")
{
    bool is_kinematic = false;
    bool has_body = true;
    SUBCASE("体のある Dynamic")
    {
    }
    SUBCASE("体のある Kinematic")
    {
        is_kinematic = true;
    }
    SUBCASE("体がまだ無い Dynamic")
    {
        has_body = false;
    }
    KeepFixture fixture(MakeDontDestroySceneA(), true);
    fixture.Get(PLAYER).Add(
        SDEngine::Scene::Rigidbody{.angular_damping = 0.0f, .use_gravity = false, .is_kinematic = is_kinematic});
    if (has_body)
    {
        fixture.test.RunFrame();
    }
    fixture.Keep(PLAYER);
    SDEngine::Scene::RigidbodyControl control(fixture.test.scene, fixture.Get(PLAYER));
    if (is_kinematic)
    {
        control.MovePosition({5.0f, 0.0f, 0.0f});
    }
    else
    {
        control.AddForce({10.0f, 0.0f, 0.0f}, SDEngine::Scene::ForceMode::Impulse);
    }

    for (const std::string_view name : {"B", "A"})
    {
        CAPTURE(name);
        fixture.SwitchTo(name);
        const float speed = control.GetLinearVelocity().x;
        if (is_kinematic)
        {
            CHECK(SDEngine::Tests::IsNear(speed, name == "B" ? 200.0f : 0.0f, 0.05f));
            const Vector3 position = fixture.Get(PLAYER).Read<Transform>().local_position;
            CHECK(SDEngine::Tests::IsNear(position, {5.0f, 0.0f, 0.0f}, 0.001f));
        }
        else
        {
            CHECK(SDEngine::Tests::IsNear(speed, 10.0f, 0.001f));
        }
    }
}

TEST_CASE("dont destroy on load: a body keeps its velocity")
{
    KeepFixture fixture(MakeDontDestroySceneA({},
                                              [](Scene& scene) {
                                                  scene.FindEntity(TestGuid(PLAYER))
                                                      ->Add(SDEngine::Scene::Rigidbody{.linear_damping = 0.0f,
                                                                                       .angular_damping = 0.0f});
                                              }),
                        true);
    SDEngine::Asset::PhysicsManagerSettings settings;
    settings.gravity = {};
    fixture.test.runner->SetPhysicsSettings(settings);
    fixture.test.RunFrame();
    SDEngine::Scene::PhysicsScene* physics = fixture.test.scene.GetPhysicsScene();
    REQUIRE(physics != nullptr);
    const auto body = physics->FindBody(TestGuid(PLAYER));
    REQUIRE(body.has_value());
    physics->GetWorld().SetBodyVelocity(*body, {.linear = {5.0f, 0.0f, 0.0f}});
    fixture.Keep(PLAYER);

    for (const std::string_view name : {"B", "A"})
    {
        CAPTURE(name);
        fixture.SwitchTo(name);
        CHECK(physics->FindBody(TestGuid(PLAYER)) == body);
        const Vector3 velocity = physics->GetWorld().GetBodyVelocity(*body).linear;
        CHECK(SDEngine::Tests::IsNear(velocity, {5.0f, 0.0f, 0.0f}, 0.001f));
    }
    const Entity reloaded = FindReloaded(fixture.test.scene, "Player", TestGuid(PLAYER));
    const auto new_body = physics->FindBody(reloaded.GetGuid());
    REQUIRE(new_body.has_value());
    CHECK(physics->GetWorld().GetBodyVelocity(*new_body).linear == Vector3{});
}

TEST_CASE("dont destroy on load: a stopped game only warns")
{
    KeepFixture fixture;
    const LogCapture log;
    fixture.test.controller.SetState(PlayState::Stopped);
    fixture.test.on_always = [](SystemContext& context) {
        context.scene_manager->DontDestroyOnLoad(*context.scene.FindEntity(TestGuid(PLAYER)));
        context.scene_manager->DontDestroyOnLoad(TestGuid(PLAYER));
    };
    fixture.test.RunFrame();
    fixture.test.on_always = {};
    CHECK(log.warnings.size() == 2);
    CHECK_FALSE(fixture.test.scene.HasAny<SceneMembership>());

    fixture.test.controller.SetState(PlayState::Playing);
    fixture.test.RunFrame();
    fixture.SwitchTo("B");
    CHECK(fixture.test.scene.GetEntityCount() == SCENE_B_COUNT);
    CHECK(log.warnings.size() == 2);
}

TEST_CASE("dont destroy on load: one hundred reloads add only the scene")
{
    KeepFixture fixture;
    fixture.Keep(PLAYER);
    for (uint32_t index = 0; index < 100; ++index)
    {
        fixture.SwitchTo("A");
        REQUIRE(fixture.test.scene.GetEntityCount() == KEPT_COUNT + SCENE_COUNT);
    }
}
