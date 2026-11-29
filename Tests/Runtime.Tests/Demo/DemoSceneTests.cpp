#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>

#include <doctest/doctest.h>

#include "Common/OrbitReference.h"
#include "Common/TestFiles.h"
#include "Core/TaskScheduler.h"
#include "Scene/Animator.h"
#include "Scene/ClipKeyInput.h"
#include "Scene/EntityInfo.h"
#include "Scene/OrbitCamera.h"
#include "Scene/PlayController.h"
#include "Scene/PlayInput.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"
#include "Scene/Transform.h"
#include "Scene/TransformSystem.h"

// デモのシーン（demo_outdoor.scene）で、数字キーのクリップの切り替えと、Orbit Camera が動く（CPU の部分）。
// Game View の表示と、Animator がポーズを混ぜる部分（クリップの実体が要る）は、このテストでは確かめない。
namespace
{
    namespace Scn = SDEngine::Scene;
    using SDEngine::InputEventType;
    using SDEngine::Tests::Double3;

    // OrbitCameraSystemTests と同じ値。
    constexpr double TOLERANCE = 1e-5;
    constexpr double PIVOT_HEIGHT = 1.0;

    // demo_outdoor.scene を読み、names のシステムだけを、前後の指定を外して再生中で回す。
    template <size_t N> struct DemoFixture
    {
        explicit DemoFixture(const std::array<std::string_view, N>& names)
        {
            const auto bytes = SDEngine::Tests::ReadAllBytes(SDEngine::Tests::FindRepositoryRoot() / "Assets" /
                                                             "Scenes" / "demo_outdoor.scene");
            REQUIRE(Scn::LoadSceneYaml(this->scene, bytes).has_value());

            std::array<Scn::SystemDesc, N> table;
            for (size_t i = 0; i < N; ++i)
            {
                const auto desc = Scn::SystemRegistry::Get().Find(names[i]);
                REQUIRE(desc.has_value());
                table[i] = desc->get();
                table[i].before.clear();
                table[i].after.clear();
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
    DemoFixture<1> fixture({"OrbitCameraSystem"});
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
