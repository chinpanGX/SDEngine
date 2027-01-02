#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include <Windows.h>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "AnimatorControllerTestHelpers.h"
#include "Common/PlayerPrefsGuard.h"
#include "Core/Guid.h"
#include "Core/Reflection/TypeRegistry.h"
#include "Scene/Animation/AnimatorControl.h"
#include "Scene/AudioTestHelpers.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/EntityInfo.h"
#include "Scene/ParticleSceneTestHelpers.h"
#include "Scene/Particles/ParticleControl.h"
#include "Scene/Particles/ParticleSystemSystem.h"
#include "Scene/PlayerPrefs.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"
#include "Scene/SceneWriter.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemSchedule.h"
#include "Scene/Transform.h"

namespace
{
    // 同じ名前の登録は 2 回できないので、DLL を読むのはプロセスで 1 回だけにする。DLL は外さない。
    bool LoadScriptFixture()
    {
        static const HMODULE module = LoadLibraryA("ScriptFixture.dll");
        return module != nullptr;
    }
}

TEST_CASE("ScriptRegistration: a component from a script DLL is registered like a built-in one and marked as script")
{
    REQUIRE(LoadScriptFixture());

    const auto info = SDEngine::TypeRegistry::Get().FindComponent("FixtureComponent");
    REQUIRE(info.has_value());
    CHECK(info->get().is_script);
    CHECK(info->get().category == "Script");
    CHECK(info->get().fields.size() == 3);
    CHECK(info->get().default_to_json() == nlohmann::json{{"speed", 1.5f}, {"count", 3}, {"label", "fixture"}});
    CHECK(SDEngine::Scene::ComponentRegistry::Get().Find("FixtureComponent").has_value());

    // 組み込みと、テストの exe の中のコンポーネントには、印が付かない。
    for (const char* name : {"Transform", "TestPose"})
    {
        CAPTURE(name);
        const auto other = SDEngine::TypeRegistry::Get().FindComponent(name);
        REQUIRE(other.has_value());
        CHECK_FALSE(other->get().is_script);
    }
}

TEST_CASE("ScriptRegistration: a system from a script DLL appears in the schedule at the specified position")
{
    REQUIRE(LoadScriptFixture());

    const auto& systems = SDEngine::Scene::SystemRegistry::Get();
    REQUIRE(systems.Find("FixtureSystem").has_value());
    const auto schedule = SDEngine::Scene::BuildSchedule(systems.GetSystems());
    REQUIRE(schedule.has_value());
    const auto order = schedule->GetOrder(SDEngine::FrameTiming::Simulation);
    const auto transform = std::ranges::find(order, "TransformSystem");
    const auto fixture = std::ranges::find(order, "FixtureSystem");
    const auto dummy = std::ranges::find(order, "TestDummySystem");
    REQUIRE(transform != order.end());
    REQUIRE(fixture != order.end());
    REQUIRE(dummy != order.end());
    CHECK(transform < fixture);
    CHECK(fixture < dummy);
}

TEST_CASE("ScriptRegistration: RoundTrip of an entity with a script component through the scene file is identical")
{
    REQUIRE(LoadScriptFixture());
    const auto found = SDEngine::Scene::ComponentRegistry::Get().Find("FixtureComponent");
    REQUIRE(found.has_value());
    const SDEngine::Scene::ComponentOps& operations = found->get();

    SDEngine::Scene::Scene scene;
    const SDEngine::Guid guid = *SDEngine::Guid::Parse("00000000000000000000000000000001");
    const auto entity = scene.CreateEntity(guid);
    REQUIRE(entity.has_value());
    entity->Add(SDEngine::Scene::EntityInfo{.name = "scripted"});
    entity->Add(SDEngine::Scene::Transform{});
    // 型は DLL の中にあるので、名前で引いた操作から付ける。
    const nlohmann::json value = {{"speed", 2.5f}, {"count", 7}, {"label", "a \"quoted\" label"}};
    REQUIRE(operations.AddFromJson(*entity, value).has_value());
    REQUIRE(operations.Has(*entity));

    const auto text = SDEngine::Scene::WriteSceneYaml(scene);
    REQUIRE(text.has_value());

    SDEngine::Scene::Scene loaded;
    const auto result = SDEngine::Scene::LoadSceneYaml(loaded, *text);
    INFO((result.has_value() ? std::string() : result.error().message));
    REQUIRE(result.has_value());
    const auto loaded_entity = loaded.FindEntity(guid);
    REQUIRE(loaded_entity.has_value());
    REQUIRE(operations.Has(*loaded_entity));
    CHECK(operations.ToJson(*loaded_entity) == value);
    CHECK(*SDEngine::Scene::WriteSceneYaml(loaded) == *text);
}

TEST_CASE("script assembly: animator functions work from a script")
{
    REQUIRE(LoadScriptFixture());
    SDEngine::Asset::AnimatorControllerDesc desc;
    desc.parameters = {{.name = "Go", .type = SDEngine::Asset::AnimatorParameterType::Bool}};
    desc.states = {{.name = "Idle"}, {.name = "Walk"}}; // Motion は空。遷移は無い
    desc.default_state = 0;
    SDEngine::Tests::AnimatorTesting::ControllerProvider controllers;
    controllers.Replace(SDEngine::Tests::AnimatorTesting::CONTROLLER_REF, desc);

    SDEngine::Scene::Scene scene;
    const auto entity = scene.CreateEntity(*SDEngine::Guid::Parse("00000000000000000000000000000001"));
    REQUIRE(entity.has_value());
    entity->Add(SDEngine::Scene::Transform{});
    entity->Add(SDEngine::Scene::EntityInfo{.name = "FixtureAnimator"});
    entity->Add(SDEngine::Scene::Animator{.controller = SDEngine::Tests::AnimatorTesting::CONTROLLER_REF});

    const auto fixture_desc = SDEngine::Scene::SystemRegistry::Get().Find("FixtureSystem");
    REQUIRE(fixture_desc.has_value());
    const auto fixture = fixture_desc->get().factory();
    SDEngine::Scene::AnimatorSystem animator;
    // FixtureSystem は TransformSystem のあとなので、本番でも AnimatorSystem のあとに動く。
    const auto run_frame = [&] {
        SDEngine::Scene::SystemContext context{scene, SDEngine::Scene::FrameTime{0.1f, 0}};
        animator.Update(context);
        fixture->Update(context);
    };
    SDEngine::Scene::SetAnimationProvider(&controllers);
    const SDEngine::Scene::AnimatorControl control(scene, *entity);
    run_frame();
    CHECK(control.GetBool("Go"));
    const auto first = control.GetCurrentState();
    run_frame();
    const auto second = control.GetCurrentState();
    SDEngine::Scene::SetAnimationProvider(nullptr);

    REQUIRE(first.has_value());
    CHECK(first->name == SDEngine::Scene::AnimatorId("Idle")); // Play は次のフレームまで効かない
    CHECK(first->progress == doctest::Approx(0.1).epsilon(0.001));
    REQUIRE(second.has_value());
    CHECK(second->name == SDEngine::Scene::AnimatorId("Walk"));
    CHECK(second->progress == 0.0);
}

TEST_CASE("script assembly: audio mixer functions work from a script")
{
    REQUIRE(LoadScriptFixture());
    constexpr int64_t BGM_FILE_ID = 24300010;
    const SDEngine::AssetRef bgm{SDEngine::Tests::TestGuid(4960), BGM_FILE_ID};
    auto desc = std::make_shared<SDEngine::Asset::AudioMixerDesc>();
    desc->groups = {{.file_id = 24300002, .name = "Master"}, {.file_id = BGM_FILE_ID, .name = "Bgm", .parent = 0}};
    desc->snapshots = {{.file_id = 24500006, .name = "Snapshot", .volumes = {0.0f, 0.0f}}};
    desc->exposed_parameters = {{.name = "BgmVolume", .group = 1}};

    SDEngine::Tests::AudioFixture fixture;
    fixture.mixers.Set(bgm.guid, std::move(desc));
    fixture.AddListener();
    const SDEngine::Scene::Entity source = fixture.AddSource(
        SDEngine::Scene::AudioSource{.audio_clip = SDEngine::Tests::DEFAULT_AUDIO_CLIP, .output = bgm, .loop = true});
    source.Get<SDEngine::Scene::EntityInfo>().name = "FixtureMixer";
    fixture.Run(3);

    CHECK(fixture.runner->GetAudioOutput().GetMixers().GetFloat(bgm, "BgmVolume") == -20.0f);
    CHECK(SDEngine::Tests::Near(fixture.LastPair().left, 0.1f * SDEngine::Tests::CENTER_LEVEL));
}

TEST_CASE("ScriptRegistration: the fixture plays a one shot from the DLL")
{
    REQUIRE(LoadScriptFixture());
    const char* name = "FixturePlayOneShot";
    float expected = 3.0f * SDEngine::Tests::CENTER_LEVEL;
    SUBCASE("名前が合う")
    {
    }
    SUBCASE("ほかの名前")
    {
        name = "Other";
        expected = 0.0f;
    }
    // DLL を読んだあとに作るので、登録済みの全部のシステムに DLL のシステムが入る。
    SDEngine::Tests::AudioFixture fixture;
    fixture.AddListener();
    const SDEngine::Scene::Entity source = fixture.AddSource(
        SDEngine::Scene::AudioSource{.audio_clip = SDEngine::Tests::DEFAULT_AUDIO_CLIP, .play_on_awake = false});
    source.Get<SDEngine::Scene::EntityInfo>().name = name;
    fixture.Run(3);
    CHECK(SDEngine::Tests::Near(fixture.LastPair().left, expected));
    CHECK(SDEngine::Tests::Near(fixture.LastPair().right, expected));
}

TEST_CASE("ScriptRegistration: the fixture writes PlayerPrefs from the DLL")
{
    const SDEngine::Tests::PlayerPrefsGuard guard;
    REQUIRE(LoadScriptFixture());
    SDEngine::Scene::Scene scene;
    const auto entity = scene.CreateEntity(*SDEngine::Guid::Parse("00000000000000000000000000000001"));
    REQUIRE(entity.has_value());
    entity->Add(SDEngine::Scene::EntityInfo{.name = "FixturePlayerPrefs"});
    const auto fixture_desc = SDEngine::Scene::SystemRegistry::Get().Find("FixtureSystem");
    REQUIRE(fixture_desc.has_value());
    const auto fixture = fixture_desc->get().factory();
    SDEngine::Scene::SystemContext context{scene, SDEngine::Scene::FrameTime{0.1f, 0}};

    fixture->Update(context);

    CHECK(SDEngine::Scene::PlayerPrefs::GetInt("Fixture") == 7);
}

TEST_CASE("ScriptRegistration: the fixture converts a struct to JSON in the DLL")
{
    REQUIRE(LoadScriptFixture());
    SDEngine::Scene::Scene scene;
    const auto entity = scene.CreateEntity(*SDEngine::Guid::Parse("00000000000000000000000000000001"));
    REQUIRE(entity.has_value());
    entity->Add(SDEngine::Scene::EntityInfo{.name = "FixtureJson"});
    const auto fixture_desc = SDEngine::Scene::SystemRegistry::Get().Find("FixtureSystem");
    REQUIRE(fixture_desc.has_value());
    const auto fixture = fixture_desc->get().factory();
    SDEngine::Scene::SystemContext context{scene, SDEngine::Scene::FrameTime{0.1f, 0}};

    fixture->Update(context);

    CHECK(entity->Read<SDEngine::Scene::EntityInfo>().name == "FixtureJson:Ok");
}

TEST_CASE("ScriptRegistration: the fixture emits particles from the DLL")
{
    REQUIRE(LoadScriptFixture());
    const char* name = "FixtureParticles";
    size_t expected = 5;
    SUBCASE("名前が合う")
    {
    }
    SUBCASE("ほかの名前")
    {
        name = "Other";
        expected = 0;
    }
    SDEngine::Scene::Scene scene;
    const auto entity = scene.CreateEntity(*SDEngine::Guid::Parse("00000000000000000000000000000001"));
    REQUIRE(entity.has_value());
    entity->Add(SDEngine::Scene::EntityInfo{.name = name});
    SDEngine::Scene::ParticleSystem system = SDEngine::Tests::MakeSystem();
    system.play_on_awake = false;
    entity->Add(system);
    const auto fixture_desc = SDEngine::Scene::SystemRegistry::Get().Find("FixtureSystem");
    REQUIRE(fixture_desc.has_value());
    const auto fixture = fixture_desc->get().factory();
    SDEngine::Scene::SystemContext context{scene, SDEngine::Scene::FrameTime{0.1f, 0}};

    fixture->Update(context);

    CHECK(SDEngine::Tests::CopyParticles(scene, *entity).size() == expected);
}

TEST_CASE("ScriptRegistration: the fixture rewrites particles from the DLL")
{
    REQUIRE(LoadScriptFixture());
    const char* name = "FixtureParticleList";
    float expected_x = 7.0f;
    float expected_size = 1.0f;
    float expected_alpha = 0.4f;
    SUBCASE("名前が合う")
    {
    }
    SUBCASE("ほかの名前")
    {
        name = "Other";
        expected_x = 0.0f;
        expected_size = 2.0f;
        expected_alpha = 0.8f;
    }
    SDEngine::Scene::Scene scene;
    const auto entity = scene.CreateEntity(*SDEngine::Guid::Parse("00000000000000000000000000000001"));
    REQUIRE(entity.has_value());
    entity->Add(SDEngine::Scene::EntityInfo{.name = name});
    SDEngine::Scene::ParticleSystem system = SDEngine::Tests::MakeSystem();
    system.play_on_awake = false;
    system.start_size = SDEngine::Tests::MakeConstant(2.0f);
    system.start_color.max_color = {1.0f, 1.0f, 1.0f, 0.8f};
    // 既定の曲線は 0 から始まり、出した直後の大きさが 0 になるので、一定の値にする。
    system.size_over_lifetime_enabled = true;
    system.size_over_lifetime = SDEngine::Tests::MakeConstant(0.5f);
    system.color_over_lifetime_enabled = true;
    system.color_over_lifetime.min_max_state = SDEngine::MinMaxGradientMode::Color;
    system.color_over_lifetime.max_color = {1.0f, 1.0f, 1.0f, 0.5f};
    entity->Add(system);
    SDEngine::Scene::ParticleControl(scene, *entity).Emit(3);
    const auto fixture_desc = SDEngine::Scene::SystemRegistry::Get().Find("FixtureSystem");
    REQUIRE(fixture_desc.has_value());
    const auto fixture = fixture_desc->get().factory();
    SDEngine::Scene::SystemContext context{scene, SDEngine::Scene::FrameTime{0.1f, 0}};

    fixture->Update(context);

    const std::vector<SDEngine::Scene::Particle> particles = SDEngine::Tests::CopyParticles(scene, *entity);
    REQUIRE(particles.size() == 3);
    for (const SDEngine::Scene::Particle& particle : particles)
    {
        CHECK(std::abs(particle.position.x - expected_x) <= 0.001f);
        CHECK(std::abs(particle.start_size - expected_size) <= 0.001f);
        CHECK(std::abs(particle.start_color.a - expected_alpha) <= 0.001f);
    }
}

TEST_CASE("script assembly: particle collision events")
{
    REQUIRE(LoadScriptFixture());
    const char* name = "FixtureParticleCollisions";
    const char* expected = "FixtureParticleCollisions:2";
    SUBCASE("名前が合う")
    {
    }
    SUBCASE("ほかの名前")
    {
        name = "Other";
        expected = "Other";
    }
    SDEngine::Scene::Scene scene;
    const SDEngine::Scene::Entity plane = *scene.CreateEntity(SDEngine::Tests::TestGuid(2));
    plane.Add(SDEngine::Scene::Transform{});
    const SDEngine::Scene::Entity entity = *scene.CreateEntity(SDEngine::Tests::TestGuid(1));
    entity.Add(SDEngine::Scene::Transform{});
    entity.Add(SDEngine::Scene::EntityInfo{.name = name});
    SDEngine::Scene::ParticleSystem system = SDEngine::Tests::MakeSystem();
    system.simulation_space = SDEngine::Scene::ParticleSimulationSpace::World;
    system.rate_over_time = SDEngine::Tests::MakeConstant(0.0f);
    system.collision_enabled = true;
    system.collision_planes = {{plane.GetGuid()}};
    system.collision_send_messages = true;
    entity.Add(system);
    const auto fixture_desc = SDEngine::Scene::SystemRegistry::Get().Find("FixtureSystem");
    REQUIRE(fixture_desc.has_value());
    const auto fixture = fixture_desc->get().factory();
    SDEngine::Scene::ParticleSystemSystem particle_system;
    const auto run_frame = [&] {
        SDEngine::Scene::SystemContext context{scene, SDEngine::Scene::FrameTime{0.02f, 0}};
        fixture->Update(context);
        particle_system.Update(context);
    };

    run_frame();
    SDEngine::Scene::Particle particle{
        .position = {0.0f, 0.15f, 0.0f}, .velocity = {0.0f, -5.0f, 0.0f}, .lifetime = 5.0f, .start_size = 0.2f};
    std::vector<SDEngine::Scene::Particle> particles = {particle, particle};
    particles[1].position.x = 1.0f;
    SDEngine::Scene::ParticleControl(scene, entity).SetParticles(particles);
    run_frame();
    CHECK(entity.Read<SDEngine::Scene::EntityInfo>().name == name);
    run_frame();
    CHECK(entity.Read<SDEngine::Scene::EntityInfo>().name == expected);
}
