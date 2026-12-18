#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "Common/OrbitReference.h"
#include "Common/TestGuid.h"
#include "Core/Reflection/TypeRegistry.h"
#include "Core/TaskScheduler.h"
#include "Scene/Animator.h"
#include "OrbitCamera.h"
#include "Scene/PlayController.h"
#include "Scene/PlayInput.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"
#include "Scene/Transform.h"
#include "Scene/TransformSystem.h"
#include "Scene/VirtualCamera.h"
#include "Scene/VirtualCameraLookAt.h"
#include "Scene/VirtualCameraOrbit.h"

// Orbit Camera を付けた仮想カメラが、再生中に、中心のまわりを回る。Orbit Camera のスクリプトは、回すコンポーネントの
// 軸を書くだけなので、Transform を決める CameraMotionSystem も一緒に回して、Transform を比べる。
//  期待値は Common/OrbitReference.h が、実装と別に double で計算する。
namespace
{
    using SDEngine::Int2;
    using SDEngine::Vector3;
    using SDEngine::Scene::Animator;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::OrbitCamera;
    using SDEngine::Scene::Transform;
    using SDEngine::Scene::VirtualCamera;
    using SDEngine::Scene::VirtualCameraLookAt;
    using SDEngine::Scene::VirtualCameraOrbit;
    using SDEngine::Tests::Double3;
    using SDEngine::Tests::OrbitReference;
    using SDEngine::Tests::OrbitStart;
    using SDEngine::Tests::PositionError;
    using SDEngine::Tests::ReferenceOrbit;
    using SDEngine::Tests::ReferenceStart;
    using SDEngine::Tests::RotationError;
    using SDEngine::Tests::TestGuid;

    // 許容値（位置は m、回転はクォータニオンの成分）。
    constexpr double TOLERANCE = 1e-5;
    // 中心の高さ（暫定値。Target の根の位置 + 上へ 1.0 m）。
    constexpr double PIVOT_HEIGHT = 1.0;

    // 自己登録された OrbitCameraSystem と CameraMotionSystem を、ランタイムと同じ SystemRunner で 1
    // フレームずつ回す（再生中）。
    struct OrbitFixture
    {
        OrbitFixture()
        {
            const auto desc = SDEngine::Scene::SystemRegistry::Get().Find("OrbitCameraSystem");
            REQUIRE(desc.has_value());
            CHECK(desc->get().timing == SDEngine::FrameTiming::Simulation);
            CHECK(desc->get().run_mode == SDEngine::Scene::SystemRunMode::PlayingOnly);
            const auto motion = SDEngine::Scene::SystemRegistry::Get().Find("CameraMotionSystem");
            REQUIRE(motion.has_value());
            std::array<SDEngine::Scene::SystemDesc, 2> table = {desc->get(), motion->get()};
            // AnimatorSystem と TransformSystem はこの表に入れないので、その前後の指定を外す。
            // 登録どおりの順番は、下の「runs after the Animator system」が確かめる。
            table[0].before = {"CameraMotionSystem"};
            table[0].after.clear();
            table[1].before.clear();
            table[1].after.clear();
            const auto schedule = SDEngine::Scene::BuildSchedule(table);
            REQUIRE(schedule.has_value());
            this->runner.emplace(*schedule);
            this->controller.SetState(SDEngine::Scene::PlayState::Playing);
        }

        Entity AddEntity(const SDEngine::Guid& guid, const Vector3& position)
        {
            Entity entity = *this->scene.CreateEntity(guid);
            entity.Add(Transform{.local_position = position});
            return entity;
        }

        Entity AddCharacter(const SDEngine::Guid& guid, const Vector3& position)
        {
            Entity entity = this->AddEntity(guid, position);
            entity.Add(Animator{});
            return entity;
        }

        Entity AddCamera(const SDEngine::Guid& guid, const Vector3& position, bool orbit)
        {
            Entity entity = this->AddEntity(guid, position);
            // デモのシーンと同じ組み方: 中心は Target の根 + 上へ 1.0 m、上下は 80 度まで、位置は遅らせない。
            entity.Add(VirtualCamera{});
            entity.Add(VirtualCameraOrbit{.target_offset = {0.0f, static_cast<float>(PIVOT_HEIGHT), 0.0f},
                                          .vertical_axis_max = 80.0f,
                                          .position_damping = {0.0f, 0.0f, 0.0f}});
            entity.Add(VirtualCameraLookAt{.look_at_offset = {0.0f, static_cast<float>(PIVOT_HEIGHT), 0.0f}});
            if (orbit)
            {
                entity.Add(OrbitCamera{});
            }
            return entity;
        }

        // Game View の入力（PlayInputSystem が作る値）を直接置いて、1 フレーム回す。
        // 先に呼ぶ UpdateTransforms は、前のフレームの TransformSystem の代わり。
        void Run(bool right_button = false, Int2 mouse_delta = {}, float wheel_steps = 0.0f)
        {
            SDEngine::Scene::UpdateTransforms(this->scene);
            this->play_input.right_button = right_button;
            this->play_input.mouse_delta = mouse_delta;
            this->play_input.wheel_steps = wheel_steps;
            this->scheduler.BeginFrame();
            this->play_input.play_state = this->controller.GetState();
            this->runner->Run(this->scene, this->controller.BeginFrame(), &this->play_input);
        }

        SDEngine::TaskScheduler scheduler;
        std::optional<SDEngine::Scene::SystemRunner> runner;
        SDEngine::Scene::Scene scene;
        SDEngine::Scene::PlayController controller;
        SDEngine::Scene::PlayInput play_input;
    };

    // character（ワールドの位置）を中心にしたときの、カメラの期待値。
    OrbitReference Expected(const Double3& character, double yaw_degrees, double pitch_degrees, double distance)
    {
        return ReferenceOrbit({character.x, character.y + PIVOT_HEIGHT, character.z}, yaw_degrees, pitch_degrees,
                              distance);
    }

    // カメラの最初の位置から求めた角度と距離（範囲の中にある位置で使う）。
    OrbitStart Start(const Double3& camera, const Double3& character)
    {
        return ReferenceStart(camera, {character.x, character.y + PIVOT_HEIGHT, character.z});
    }

    void CheckCamera(const Entity& camera, const OrbitReference& expected)
    {
        const Transform& transform = camera.Read<Transform>();
        CHECK(PositionError(transform.local_position, expected.position) <= TOLERANCE);
        CHECK(RotationError(transform.local_rotation, expected.rotation) <= TOLERANCE);
    }

    bool SameTransform(const Transform& a, const Transform& b)
    {
        return a.local_position == b.local_position && a.local_rotation == b.local_rotation &&
               a.local_scale == b.local_scale;
    }

    const Vector3 CHARACTER_POSITION{2.0f, 0.0f, 3.0f};
    const Double3 CHARACTER{2.0, 0.0, 3.0};
    const Vector3 CAMERA_POSITION{4.0f, 2.5f, -1.0f};
    const Double3 CAMERA{4.0, 2.5, -1.0};
}

// カメラが期待の位置と向きに動く
TEST_CASE("orbit camera system moves the camera to the expected transform")
{
    OrbitFixture fixture;
    fixture.AddCharacter(TestGuid(1), CHARACTER_POSITION);
    const Entity camera = fixture.AddCamera(TestGuid(2), CAMERA_POSITION, true);
    const OrbitStart start = Start(CAMERA, CHARACTER);

    // 入力なしの最初のフレーム: 位置はそのままで、中心を向く。
    fixture.Run();
    CheckCamera(camera, Expected(CHARACTER, start.yaw_degrees, start.pitch_degrees, start.distance));
    CHECK(PositionError(camera.Read<Transform>().local_position, CAMERA) <= TOLERANCE);

    // 右ドラッグで右へ 40 画素、上へ 20 画素、ホイールを寄る向きに 2 ノッチ:
    // 左右 +10 度、上下 +5 度、距離 0.9 * 0.9 倍。
    fixture.Run(true, {40, -20}, 2.0f);
    CheckCamera(camera,
                Expected(CHARACTER, start.yaw_degrees + 10.0, start.pitch_degrees + 5.0, start.distance * 0.81));

    // 入力が無いフレームは、同じ値のまま（Transform を書き直さない）。
    const Transform before = camera.Read<Transform>();
    fixture.Run();
    CHECK(SameTransform(camera.Read<Transform>(), before));

    // キャラクターが動けば、中心も動く。
    fixture.scene.FindEntity(TestGuid(1))->Get<Transform>().local_position = {-1.0f, 0.5f, 6.0f};
    fixture.Run();
    CheckCamera(camera,
                Expected({-1.0, 0.5, 6.0}, start.yaw_degrees + 10.0, start.pitch_degrees + 5.0, start.distance * 0.81));
}

// Pitch と距離は範囲に収まる
TEST_CASE("orbit camera system keeps pitch and distance in range")
{
    OrbitFixture fixture;
    fixture.AddCharacter(TestGuid(1), CHARACTER_POSITION);
    const Entity camera = fixture.AddCamera(TestGuid(2), CAMERA_POSITION, true);
    const OrbitStart start = Start(CAMERA, CHARACTER);

    // 上へ大きく回し、大きく引く: 上下 +80 度、距離 10 m で止まる。
    fixture.Run(true, {0, -100000}, -1000.0f);
    CheckCamera(camera, Expected(CHARACTER, start.yaw_degrees, 80.0, 10.0));

    // 下へ大きく回し、大きく寄る: 上下 -10 度、距離 1.0 m で止まる。
    fixture.Run(true, {0, 100000}, 1000.0f);
    CheckCamera(camera, Expected(CHARACTER, start.yaw_degrees, -10.0, 1.0));
}

// Target が空のときの対象
TEST_CASE("an empty Target uses the first entity with an Animator in Hierarchy order")
{
    OrbitFixture fixture;
    // 追加の順は first_added が先、Hierarchy の順は root の子の child が先。
    const Entity first_added = fixture.AddCharacter(TestGuid(1), {-5.0f, 0.0f, 0.0f});
    const Entity root = fixture.AddEntity(TestGuid(2), {1.0f, 0.0f, 1.0f});
    const Entity child = fixture.AddCharacter(TestGuid(3), {1.0f, 0.0f, 2.0f});
    REQUIRE(fixture.scene.SetParent(child, root, 0).has_value());
    fixture.scene.MoveToRoot(root, 0);
    const Entity camera = fixture.AddCamera(TestGuid(4), CAMERA_POSITION, true);

    // child のワールドの位置は (2, 0, 3)。
    const OrbitStart start = Start(CAMERA, CHARACTER);
    fixture.Run();
    CheckCamera(camera, Expected(CHARACTER, start.yaw_degrees, start.pitch_degrees, start.distance));

    // Target を指定すれば、そのエンティティが中心になる（角度と距離は引き継ぐ）。
    camera.Get<OrbitCamera>().target.guid = first_added.GetGuid();
    fixture.Run();
    CheckCamera(camera, Expected({-5.0, 0.0, 0.0}, start.yaw_degrees, start.pitch_degrees, start.distance));
}

// Orbit Camera を外す、付け替える
TEST_CASE("removing Orbit Camera stops the motion and moving it drives the other camera")
{
    OrbitFixture fixture;
    fixture.AddCharacter(TestGuid(1), CHARACTER_POSITION);
    const Entity first = fixture.AddCamera(TestGuid(2), CAMERA_POSITION, true);
    const Vector3 second_position{0.0f, 2.0f, 7.0f};
    const Entity second = fixture.AddCamera(TestGuid(3), second_position, false);
    const Transform second_before = second.Read<Transform>();

    // Orbit Camera を付けた方だけが動く。
    const OrbitStart first_start = Start(CAMERA, CHARACTER);
    fixture.Run(true, {40, 0}, 0.0f);
    CheckCamera(first,
                Expected(CHARACTER, first_start.yaw_degrees + 10.0, first_start.pitch_degrees, first_start.distance));
    CHECK(SameTransform(second.Read<Transform>(), second_before));

    // 外すと止まり、付け替えた方が動く。
    first.Remove<OrbitCamera>();
    second.Add(OrbitCamera{});
    const Transform first_before = first.Read<Transform>();
    const OrbitStart second_start = Start({0.0, 2.0, 7.0}, CHARACTER);
    fixture.Run(true, {40, 0}, 0.0f);
    CHECK(SameTransform(first.Read<Transform>(), first_before));
    CheckCamera(second, Expected(CHARACTER, second_start.yaw_degrees + 10.0, second_start.pitch_degrees,
                                 second_start.distance));
}

// 右ボタンが無ければ回らない
TEST_CASE("mouse motion without the right button does not turn the camera")
{
    OrbitFixture fixture;
    fixture.AddCharacter(TestGuid(1), CHARACTER_POSITION);
    const Entity camera = fixture.AddCamera(TestGuid(2), CAMERA_POSITION, true);
    const OrbitStart start = Start(CAMERA, CHARACTER);

    fixture.Run(false, {40, -20}, 0.0f);
    CheckCamera(camera, Expected(CHARACTER, start.yaw_degrees, start.pitch_degrees, start.distance));
    fixture.Run(false, {-300, 500}, 0.0f);
    CheckCamera(camera, Expected(CHARACTER, start.yaw_degrees, start.pitch_degrees, start.distance));

    // ホイールは、右ボタンが無くても効く。
    fixture.Run(false, {40, -20}, 1.0f);
    CheckCamera(camera, Expected(CHARACTER, start.yaw_degrees, start.pitch_degrees, start.distance * 0.9));
}

TEST_CASE("orbit camera system leaves the Transform alone while there is no centre")
{
    OrbitFixture fixture;
    const Entity camera = fixture.AddCamera(TestGuid(2), CAMERA_POSITION, true);
    const Transform before = camera.Read<Transform>();

    // Target が空で、Animator を持つエンティティが無い。
    fixture.Run(true, {40, -20}, 1.0f);
    CHECK(SameTransform(camera.Read<Transform>(), before));

    // Target のエンティティが無い。
    camera.Get<OrbitCamera>().target.guid = TestGuid(99);
    fixture.Run(true, {40, -20}, 1.0f);
    CHECK(SameTransform(camera.Read<Transform>(), before));

    // 中心が決まったフレームから動く。最初の角度と距離は、そのときのカメラの位置から求める。
    camera.Get<OrbitCamera>().target.guid = fixture.AddCharacter(TestGuid(1), CHARACTER_POSITION).GetGuid();
    const OrbitStart start = Start(CAMERA, CHARACTER);
    fixture.Run();
    CheckCamera(camera, Expected(CHARACTER, start.yaw_degrees, start.pitch_degrees, start.distance));
}

TEST_CASE("orbit camera system does not allocate per frame after the first frame")
{
    OrbitFixture fixture;
    fixture.AddCharacter(TestGuid(1), CHARACTER_POSITION);
    fixture.AddCamera(TestGuid(2), CAMERA_POSITION, true);
    fixture.Run(true, {3, -2}, 1.0f);
    fixture.Run(true, {3, -2}, 1.0f);
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    for (int frame = 0; frame < 10; ++frame)
    {
        fixture.Run(true, {3, -2}, 0.0f);
    }
    CHECK(SDEngine::Tests::GetThreadAllocationCount() == before);
}

TEST_CASE("orbit camera system runs after the Animator system and before the Transform system")
{
    const auto schedule = SDEngine::Scene::BuildSchedule(SDEngine::Scene::SystemRegistry::Get().GetSystems());
    REQUIRE(schedule.has_value());
    const auto order = schedule->GetOrder(SDEngine::FrameTiming::Simulation);
    const auto animator = std::ranges::find(order, std::string("AnimatorSystem"));
    const auto orbit = std::ranges::find(order, std::string("OrbitCameraSystem"));
    const auto motion = std::ranges::find(order, std::string("CameraMotionSystem"));
    const auto transform = std::ranges::find(order, std::string("TransformSystem"));
    REQUIRE(animator != order.end());
    REQUIRE(orbit != order.end());
    REQUIRE(transform != order.end());
    CHECK(animator < orbit);
    CHECK(orbit < transform);
    // 書いた軸を、同じフレームの CameraMotionSystem が使う。
    REQUIRE(motion != order.end());
    CHECK(orbit < motion);
}

TEST_CASE("orbit camera is listed under Camera with a Target field and class ID 114")
{
    const auto info = SDEngine::TypeRegistry::Get().FindComponent("OrbitCamera");
    REQUIRE(info.has_value());
    CHECK(info->get().category == "Camera");
    CHECK(info->get().class_id == 114);
    CHECK_FALSE(info->get().runtime_only);
    REQUIRE(info->get().fields.size() == 1);
    CHECK(info->get().fields[0].name == "target");
    REQUIRE(info->get().fields[0].ref.has_value());
    CHECK(info->get().fields[0].ref->kind == SDEngine::RefKind::Entity);
    CHECK(info->get().fields[0].ref->required_components == std::vector<std::string>{"Transform"});

    // 今の角度と距離は、ランタイム専用（保存しない、エディタに送らない）。
    const auto state = SDEngine::TypeRegistry::Get().FindComponent("OrbitCameraState");
    REQUIRE(state.has_value());
    CHECK(state->get().runtime_only);
}
