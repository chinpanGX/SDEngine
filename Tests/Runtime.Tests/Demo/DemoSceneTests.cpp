#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "Common/OrbitReference.h"
#include "Asset/AssetRegistry.h"
#include "Common/TestFiles.h"
#include "Core/Log.h"
#include "Core/TaskScheduler.h"
#include "Runtime/AnimationLibrary.h"
#include "Scene/Animation/AnimationProvider.h"
#include "Scene/Animator.h"
#include "Scene/AnimatorPlaybackState.h"
#include "Scene/AnimatorSystem.h"
#include "ClipKeyInput.h"
#include "Scene/EntityInfo.h"
#include "Scene/MainCamera.h"
#include "OrbitCamera.h"
#include "Scene/PlayController.h"
#include "Scene/PlayInput.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"
#include "Scene/Transform.h"
#include "Scene/TransformSystem.h"
#include "Scene/VrmNodeReference.h"

// デモのシーン（demo_outdoor.scene）で、数字キーのクリップの切り替え、Animator がポーズを書くこと、Orbit Camera
// が動く（CPU の部分）。 Animator は、Runtime.exe と同じ AnimationLibrary で、同梱の .vrm と .vrma を読む。Game View
// の表示は、このテストでは確かめない。
namespace
{
    namespace Scn = SDEngine::Scene;
    using SDEngine::InputEventType;
    using SDEngine::Tests::Double3;

    // OrbitCameraSystemTests と同じ値。
    constexpr double TOLERANCE = 1e-5;
    constexpr double PIVOT_HEIGHT = 1.0;

    // Samples/Demo/Assets/Scripts の .h.meta から、m_Script の GUID を型名（.h のファイル名）にする。Runtime.exe が
    // プロジェクトの GUID の表で引くのと同じ決まり。
    std::optional<std::string> FindScriptType(std::string_view guid_text)
    {
        const std::string guid_line = "guid: " + std::string(guid_text);
        const auto scripts = SDEngine::Tests::FindRepositoryRoot() / "Samples" / "Demo" / "Assets" / "Scripts";
        for (const auto& entry : std::filesystem::directory_iterator(scripts))
        {
            const std::string name = entry.path().filename().string();
            if (!name.ends_with(".h.meta"))
            {
                continue;
            }
            const auto meta = SDEngine::Tests::ReadAllBytes(entry.path());
            if (std::string_view(meta).find(guid_line) != std::string_view::npos)
            {
                return name.substr(0, name.size() - std::string_view(".h.meta").size());
            }
        }
        return std::nullopt;
    }

    // demo_outdoor.scene を読み、names のシステムだけを、再生中で回す。
    template <size_t N> struct DemoFixture
    {
        explicit DemoFixture(const std::array<std::string_view, N>& names)
        {
            const auto bytes = SDEngine::Tests::ReadAllBytes(SDEngine::Tests::FindRepositoryRoot() / "Samples" / "Demo" / "Assets" /
                                                             "Scenes" / "demo_outdoor.scene");
            REQUIRE(Scn::LoadSceneYaml(this->scene, bytes, {}, FindScriptType).has_value());

            std::array<Scn::SystemDesc, N> table;
            for (size_t i = 0; i < N; ++i)
            {
                const auto desc = Scn::SystemRegistry::Get().Find(names[i]);
                REQUIRE(desc.has_value());
                table[i] = desc->get();
                // 表に無いシステムへの前後の指定だけを外す。表の中どうしの順番は、登録どおりにする。
                const auto outside = [&names](const auto& name) {
                    return std::ranges::find(names, std::string_view(name)) == names.end();
                };
                std::erase_if(table[i].before, outside);
                std::erase_if(table[i].after, outside);
            }
            const auto schedule = Scn::BuildSchedule(table);
            REQUIRE(schedule.has_value());
            this->runner.emplace(*schedule);
            this->controller.SetState(Scn::PlayState::Playing);
        }

        // 先に呼ぶ UpdateTransforms は、前のフレームの TransformSystem の代わり。
        void Run()
        {
            Scn::UpdateTransforms(this->scene);
            this->scheduler.BeginFrame();
            this->play_input.play_state = this->controller.GetState();
            this->runner->Run(this->scene, this->controller.BeginFrame(), &this->play_input);
        }

        template <typename T> std::optional<Scn::Entity> FindWith(std::string_view name = {})
        {
            std::optional<Scn::Entity> found;
            this->scene.template ForEach<T>([&](Scn::Entity entity) {
                if (!found && (name.empty() || entity.template Read<Scn::EntityInfo>().name == name))
                {
                    found = entity;
                }
            });
            return found;
        }

        SDEngine::TaskScheduler scheduler;
        std::optional<Scn::SystemRunner> runner;
        Scn::Scene scene;
        Scn::PlayController controller;
        Scn::PlayInput play_input;
    };

    Double3 ToDouble3(const SDEngine::Vector3& v)
    {
        return {v.x, v.y, v.z};
    }

    constexpr float FRAME = 1.0f / 60.0f;

    // カテゴリ Animation のログの文を、情報と警告に分けて集める（AnimatorClipSwitchTests と同じ）。
    struct AnimationLog
    {
        std::vector<std::string> info;
        std::vector<std::string> warnings;
        SDEngine::LogSinkHandle handle = SDEngine::AddLogSink([this](const SDEngine::LogEntry& entry) {
            if (entry.category != "Animation")
            {
                return;
            }
            if (entry.level == SDEngine::LogLevel::Info)
            {
                this->info.push_back(entry.message);
            }
            else if (entry.level == SDEngine::LogLevel::Warning)
            {
                this->warnings.push_back(entry.message);
            }
        });

        AnimationLog() = default;
        AnimationLog(const AnimationLog&) = delete;
        AnimationLog& operator=(const AnimationLog&) = delete;
        ~AnimationLog()
        {
            SDEngine::RemoveLogSink(this->handle);
        }
    };

    // どの終わり方でも、Animator の参照先を外す。
    struct AnimationProviderReset
    {
        AnimationProviderReset(const AnimationProviderReset&) = delete;
        AnimationProviderReset& operator=(const AnimationProviderReset&) = delete;
        explicit AnimationProviderReset(Scn::IAnimationProvider* provider)
        {
            Scn::SetAnimationProvider(provider);
        }
        ~AnimationProviderReset()
        {
            Scn::SetAnimationProvider(nullptr);
        }
    };
}

// デモのシーンの Character は、1、2 キーで Current Clip が変わる
TEST_CASE("demo scene Character switches Current Clip with number keys")
{
    DemoFixture<2> fixture({"PlayInputSystem", "ClipKeyInputSystem"});
    const auto character = fixture.FindWith<Scn::EntityInfo>("Character");
    REQUIRE(character.has_value());
    REQUIRE(character->Has<Scn::ClipKeyInput>());
    REQUIRE(character->Read<Scn::Animator>().clips.size() >= 2);
    CHECK(character->Read<Scn::Animator>().current_clip == 0);

    for (const auto [key, expected] : {std::pair{int32_t{'2'}, 1}, std::pair{int32_t{'1'}, 0}})
    {
        CAPTURE(key);
        const std::array<SDEngine::InputEvent, 3> events = {{{.type = InputEventType::FocusGained},
                                                             {.type = InputEventType::KeyDown, .key = key},
                                                             {.type = InputEventType::KeyUp, .key = key}}};
        fixture.play_input.collector.Collect(events);
        fixture.Run();
        CHECK(character->Read<Scn::Animator>().current_clip == expected);
    }
}

// デモのシーンの Orbit Camera は、Character を中心に回る
TEST_CASE("demo scene orbit camera circles around Character")
{
    // Orbit Camera のスクリプトが軸を書き、CameraMotionSystem が仮想カメラの Transform を決める。
    DemoFixture<2> fixture({"OrbitCameraSystem", "CameraMotionSystem"});
    const auto character = fixture.FindWith<Scn::EntityInfo>("Character");
    const auto camera = fixture.FindWith<Scn::OrbitCamera>();
    REQUIRE(character.has_value());
    REQUIRE(camera.has_value());

    const Double3 center = ToDouble3(character->Read<Scn::Transform>().local_position);
    const Double3 pivot{center.x, center.y + PIVOT_HEIGHT, center.z};
    const auto start = SDEngine::Tests::ReferenceStart(ToDouble3(camera->Read<Scn::Transform>().local_position), pivot);

    // 入力なしの最初のフレーム: 位置はそのままで、中心を向く。
    fixture.Run();
    auto expected = SDEngine::Tests::ReferenceOrbit(pivot, start.yaw_degrees, start.pitch_degrees, start.distance);
    CHECK(SDEngine::Tests::RotationError(camera->Read<Scn::Transform>().local_rotation, expected.rotation) <=
          TOLERANCE);

    // 右ドラッグで右へ 40 画素: 左右 +10 度。
    fixture.play_input.right_button = true;
    fixture.play_input.mouse_delta = {40, 0};
    fixture.Run();
    expected = SDEngine::Tests::ReferenceOrbit(pivot, start.yaw_degrees + 10.0, start.pitch_degrees, start.distance);
    CHECK(SDEngine::Tests::PositionError(camera->Read<Scn::Transform>().local_position, expected.position) <=
          TOLERANCE);
    CHECK(SDEngine::Tests::RotationError(camera->Read<Scn::Transform>().local_rotation, expected.rotation) <=
          TOLERANCE);
}

// デモのシーンの Character は、Animator がクリップでポーズを書き、Current Clip を 1 にすると、新しいクリップを時刻 0
// から流す
TEST_CASE("demo scene Animator poses Character and restarts clip 1 from time 0")
{
    const auto root = SDEngine::Tests::FindRepositoryRoot();
    SDEngine::Asset::AssetRegistry registry;
    registry.Scan(root, "Samples/Demo/Assets");
    SDEngine::AnimationLibrary library(registry, root);
    const AnimationProviderReset reset(&library);

    Scn::Scene scene;
    const auto bytes = SDEngine::Tests::ReadAllBytes(root / "Samples" / "Demo" / "Assets" / "Scenes" / "demo_outdoor.scene");
    REQUIRE(Scn::LoadSceneYaml(scene, bytes).has_value());
    Scn::UpdateTransforms(scene);

    std::optional<Scn::Entity> character;
    std::vector<std::pair<Scn::Entity, Scn::Transform>> nodes;
    scene.ForEach<Scn::EntityInfo>([&](Scn::Entity entity) {
        if (!character && entity.Read<Scn::EntityInfo>().name == "Character")
        {
            character = entity;
        }
    });
    scene.ForEach<Scn::VrmNodeReference>(
        [&](Scn::Entity entity) { nodes.emplace_back(entity, entity.Read<Scn::Transform>()); });
    REQUIRE(character.has_value());
    REQUIRE(character->Has<Scn::Animator>());
    REQUIRE(nodes.size() > 10);

    AnimationLog log;
    Scn::AnimatorSystem system;
    const auto update = [&](int frames) {
        for (int i = 0; i < frames; ++i)
        {
            Scn::SystemContext context{scene, Scn::FrameTime{FRAME, 0}};
            system.Update(context);
        }
    };

    // クリップ 0 を流すと、骨のノードの回転がシーンの値（フレーム 0）から変わり、再生位置が進む。
    update(10);
    size_t changed = 0;
    for (const auto& [entity, before] : nodes)
    {
        if (!(entity.Read<Scn::Transform>().local_rotation == before.local_rotation))
        {
            ++changed;
        }
    }
    CHECK(changed > 10);
    CHECK(character->Read<Scn::AnimatorPlaybackState>().position > 0.0);

    // 切り替えた更新では位置を 0 に戻し、進めない。ログは決まった形の 1 行。
    character->Get<Scn::Animator>().current_clip = 1;
    update(1);
    CHECK(character->Read<Scn::AnimatorPlaybackState>().position == 0.0);
    REQUIRE(log.info.size() == 1);
    CHECK(log.info[0] == "Animator: Character clip -> 1");
    // クリップとレストの姿勢が読めないときの警告が出ていない。
    CHECK(log.warnings.empty());
}

// Game View はメインカメラ（Tag が MainCamera
// のカメラ）だけを描く。デモのシーンを開いたときに「メインカメラがありません」が出ない。
TEST_CASE("demo scene has a main camera for the Game View")
{
    const auto root = SDEngine::Tests::FindRepositoryRoot();
    Scn::Scene scene;
    const auto bytes = SDEngine::Tests::ReadAllBytes(root / "Samples" / "Demo" / "Assets" / "Scenes" / "demo_outdoor.scene");
    REQUIRE(Scn::LoadSceneYaml(scene, bytes).has_value());

    const std::optional<Scn::Entity> camera = Scn::FindMainCamera(scene);
    REQUIRE(camera.has_value());
    CHECK(camera->Read<Scn::EntityInfo>().name == "Main Camera");
}
