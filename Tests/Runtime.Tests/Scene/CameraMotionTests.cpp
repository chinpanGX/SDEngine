#include <array>
#include <cmath>
#include <numbers>
#include <optional>

#include <doctest/doctest.h>

#include "Common/TestGuid.h"
#include "Core/TaskScheduler.h"
#include "Scene/LocalToWorld.h"
#include "Scene/PlayController.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"
#include "Scene/Transform.h"
#include "Scene/VirtualCamera.h"
#include "Scene/VirtualCameraFollow.h"
#include "Scene/VirtualCameraLookAt.h"
#include "Scene/VirtualCameraOrbit.h"

// 仮想カメラの動きのコンポーネント（回すもの、追いかけるもの、注視点に向けるもの）。
// 期待値は、仕様の式を double でそのまま計算する。
namespace
{
    using SDEngine::EntityRef;
    using SDEngine::Quaternion;
    using SDEngine::Vector3;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::LocalToWorld;
    using SDEngine::Scene::Transform;
    using SDEngine::Scene::VirtualCamera;
    using SDEngine::Scene::VirtualCameraFollow;
    using SDEngine::Scene::VirtualCameraLookAt;
    using SDEngine::Scene::VirtualCameraOrbit;
    using SDEngine::Tests::TestGuid;

    constexpr double TOLERANCE = 1e-5;
    constexpr float FRAME_SECONDS = 0.5f;
    constexpr uint32_t TARGET_ID = 1;
    constexpr uint32_t CAMERA_ID = 2;

    // 自己登録された CameraMotionSystem を、ランタイムと同じ SystemRunner で 1 フレームずつ回す。
    struct MotionFixture
    {
        MotionFixture()
        {
            const auto desc = SDEngine::Scene::SystemRegistry::Get().Find("CameraMotionSystem");
            REQUIRE(desc.has_value());
            CHECK(desc->get().timing == SDEngine::FrameTiming::Simulation);
            CHECK(desc->get().run_mode == SDEngine::Scene::SystemRunMode::PlayingOnly);
            std::array<SDEngine::Scene::SystemDesc, 1> table = {desc->get()};
            // ほかのシステムはこの表に入れないので、前後の指定を外す。
            table[0].before.clear();
            table[0].after.clear();
            const auto schedule = SDEngine::Scene::BuildSchedule(table);
            REQUIRE(schedule.has_value());
            this->runner.emplace(*schedule);
            this->controller.SetState(SDEngine::Scene::PlayState::Playing);
        }

        // 目標の位置は LocalToWorld から読まれるので、TransformSystem を回さずに直接書く。
        Entity AddTarget(const Vector3& position)
        {
            Entity entity = *this->scene.CreateEntity(TestGuid(TARGET_ID));
            entity.Add(Transform{.local_position = position});
            entity.Add(LocalToWorld{});
            MoveTarget(entity, position);
            return entity;
        }

        static void MoveTarget(Entity target, const Vector3& position)
        {
            LocalToWorld& world = target.Get<LocalToWorld>();
            world.matrix._41 = position.x;
            world.matrix._42 = position.y;
            world.matrix._43 = position.z;
        }

        Entity AddCamera(const Vector3& position = {})
        {
            Entity entity = *this->scene.CreateEntity(TestGuid(CAMERA_ID));
            entity.Add(Transform{.local_position = position});
            entity.Add(VirtualCamera{.tracking_target = EntityRef{TestGuid(TARGET_ID)},
                                     .look_at_target = EntityRef{TestGuid(TARGET_ID)}});
            return entity;
        }

        void Run()
        {
            this->scheduler.BeginFrame();
            this->runner->Run(this->scene, this->controller.BeginFrame(), FRAME_SECONDS);
        }

        SDEngine::TaskScheduler scheduler;
        std::optional<SDEngine::Scene::SystemRunner> runner;
        SDEngine::Scene::Scene scene;
        SDEngine::Scene::PlayController controller;
    };

    void CheckPosition(const Vector3& actual, double x, double y, double z)
    {
        CHECK(std::abs(actual.x - x) <= TOLERANCE);
        CHECK(std::abs(actual.y - y) <= TOLERANCE);
        CHECK(std::abs(actual.z - z) <= TOLERANCE);
    }

    double Distance(const Vector3& a, const Vector3& b)
    {
        const double x = static_cast<double>(a.x) - b.x;
        const double y = static_cast<double>(a.y) - b.y;
        const double z = static_cast<double>(a.z) - b.z;
        return std::sqrt(x * x + y * y + z * z);
    }
}

TEST_CASE("CameraMotion: the orbit places the camera on the sphere around the tracking target")
{
    struct Case
    {
        float horizontal;
        float vertical;
        float radius;
    };
    constexpr std::array<Case, 4> CASES = {
        Case{0.0f, 0.0f, 5.0f},
        Case{90.0f, 17.5f, 3.0f},
        Case{-135.0f, -10.0f, 8.0f},
        Case{30.0f, 45.0f, 2.5f},
    };
    const Vector3 target{1.0f, 2.0f, 3.0f};
    const Vector3 offset{0.5f, 1.0f, -0.25f};
    for (const Case& c : CASES)
    {
        MotionFixture fixture;
        fixture.AddTarget(target);
        Entity camera = fixture.AddCamera();
        camera.Add(VirtualCameraOrbit{.target_offset = offset,
                                      .radius = c.radius,
                                      .horizontal_axis = c.horizontal,
                                      .vertical_axis = c.vertical,
                                      .position_damping = Vector3{}});
        fixture.Run();
        // 回転（上下 v、左右 h）×（0, 0, −r）= (−r cos v sin h, r sin v, −r cos v cos h)。
        const double h = c.horizontal * std::numbers::pi / 180.0;
        const double v = c.vertical * std::numbers::pi / 180.0;
        const double r = c.radius;
        CheckPosition(camera.Read<Transform>().local_position, target.x + offset.x - r * std::cos(v) * std::sin(h),
                      target.y + offset.y + r * std::sin(v), target.z + offset.z - r * std::cos(v) * std::cos(h));
    }
}

TEST_CASE("CameraMotion: the horizontal axis wraps and the vertical axis is clamped")
{
    MotionFixture fixture;
    fixture.AddTarget(Vector3{});
    Entity camera = fixture.AddCamera();
    camera.Add(VirtualCameraOrbit{.horizontal_axis = 190.0f, .vertical_axis = 50.0f});
    fixture.Run();
    CHECK(std::abs(camera.Read<VirtualCameraOrbit>().horizontal_axis - -170.0f) <= TOLERANCE);
    CHECK(camera.Read<VirtualCameraOrbit>().vertical_axis == 45.0f);
}

TEST_CASE("CameraMotion: the vertical axis is clamped to the range of the component")
{
    MotionFixture fixture;
    fixture.AddTarget(Vector3{});
    Entity camera = fixture.AddCamera();
    camera.Add(VirtualCameraOrbit{.vertical_axis = 50.0f, .vertical_axis_max = 80.0f});
    fixture.Run();
    CHECK(camera.Read<VirtualCameraOrbit>().vertical_axis == 50.0f);
    camera.Get<VirtualCameraOrbit>().vertical_axis = 85.0f;
    fixture.Run();
    CHECK(camera.Read<VirtualCameraOrbit>().vertical_axis == 80.0f);
    camera.Get<VirtualCameraOrbit>().vertical_axis_min = -5.0f;
    camera.Get<VirtualCameraOrbit>().vertical_axis = -30.0f;
    fixture.Run();
    CHECK(camera.Read<VirtualCameraOrbit>().vertical_axis == -5.0f);
}

TEST_CASE("CameraMotion: the follow places the camera at the tracking target plus the offset")
{
    MotionFixture fixture;
    Entity target = fixture.AddTarget(Vector3{1.0f, 2.0f, 3.0f});
    Entity camera = fixture.AddCamera(Vector3{50.0f, 50.0f, 50.0f});
    camera.Add(VirtualCameraFollow{.follow_offset = Vector3{0.0f, 1.5f, -4.0f}, .position_damping = Vector3{}});
    fixture.Run();
    CheckPosition(camera.Read<Transform>().local_position, 1.0, 3.5, -1.0);
    // 2 フレーム目以降も、遅れずに追う。
    MotionFixture::MoveTarget(target, Vector3{-2.0f, 0.0f, 7.0f});
    fixture.Run();
    CheckPosition(camera.Read<Transform>().local_position, -2.0, 1.5, 3.0);
}

TEST_CASE("CameraMotion: the look at turns the camera forward to the target")
{
    constexpr std::array<Vector3, 3> CAMERA_POSITIONS = {
        Vector3{0.0f, 0.0f, -5.0f},
        Vector3{4.0f, 3.0f, 2.0f},
        Vector3{-1.0f, -6.0f, 0.5f},
    };
    const Vector3 target{1.0f, 2.0f, 3.0f};
    const Vector3 offset{0.0f, 1.0f, 0.0f};
    for (const Vector3& position : CAMERA_POSITIONS)
    {
        MotionFixture fixture;
        fixture.AddTarget(target);
        Entity camera = fixture.AddCamera(position);
        camera.Add(VirtualCameraLookAt{.look_at_offset = offset});
        fixture.Run();
        // 前（+Z）を回した向き: v' = v + 2w(q × v) + 2 q × (q × v)。
        const Quaternion& q = camera.Read<Transform>().local_rotation;
        const double qx = q.x;
        const double qy = q.y;
        const double qz = q.z;
        const double qw = q.w;
        const double cx = qy;
        const double cy = -qx;
        const double ccx = qy * 0.0 - qz * cy;
        const double ccy = qz * cx - qx * 0.0;
        const double ccz = qx * cy - qy * cx;
        const double forward_x = 2.0 * qw * cx + 2.0 * ccx;
        const double forward_y = 2.0 * qw * cy + 2.0 * ccy;
        const double forward_z = 1.0 + 2.0 * ccz;
        const double dx = static_cast<double>(target.x) + offset.x - position.x;
        const double dy = static_cast<double>(target.y) + offset.y - position.y;
        const double dz = static_cast<double>(target.z) + offset.z - position.z;
        const double length = std::sqrt(dx * dx + dy * dy + dz * dz);
        CHECK(std::abs(forward_x - dx / length) <= TOLERANCE);
        CHECK(std::abs(forward_y - dy / length) <= TOLERANCE);
        CHECK(std::abs(forward_z - dz / length) <= TOLERANCE);
        // 上は +Y（ロールなし）なので、右（+X を回した向き）は水平。
        CHECK(std::abs(2.0 * (qx * qy + qw * qz)) <= TOLERANCE);
    }
}

TEST_CASE("CameraMotion: a larger position damping leaves a larger gap after the same time")
{
    constexpr std::array<float, 4> DAMPINGS = {0.0f, 0.5f, 1.0f, 3.0f};
    std::array<double, DAMPINGS.size()> gaps{};
    for (uint32_t i = 0; i < static_cast<uint32_t>(DAMPINGS.size()); ++i)
    {
        MotionFixture fixture;
        Entity target = fixture.AddTarget(Vector3{});
        Entity camera = fixture.AddCamera();
        const float damping = DAMPINGS[i];
        camera.Add(
            VirtualCameraFollow{.follow_offset = Vector3{}, .position_damping = Vector3{damping, damping, damping}});
        // 最初のフレームは、遅れずに目標へ置く。
        fixture.Run();
        CheckPosition(camera.Read<Transform>().local_position, 0.0, 0.0, 0.0);
        const Vector3 moved{10.0f, -4.0f, 6.0f};
        MotionFixture::MoveTarget(target, moved);
        fixture.Run();
        gaps[i] = Distance(camera.Read<Transform>().local_position, moved);
    }
    CHECK(gaps[0] <= TOLERANCE);
    for (uint32_t i = 1; i < static_cast<uint32_t>(gaps.size()); ++i)
    {
        CHECK(gaps[i] > gaps[i - 1]);
    }
}

TEST_CASE("CameraMotion: new components have the Cinemachine defaults")
{
    SDEngine::Scene::Scene scene;
    Entity entity = *scene.CreateEntity(TestGuid(1));
    entity.Add(VirtualCameraOrbit{});
    entity.Add(VirtualCameraFollow{});
    entity.Add(VirtualCameraLookAt{});
    const VirtualCameraOrbit& orbit = entity.Read<VirtualCameraOrbit>();
    CHECK(orbit.target_offset == Vector3{0.0f, 0.0f, 0.0f});
    CHECK(orbit.radius == 5.0f);
    CHECK(orbit.horizontal_axis == 0.0f);
    CHECK(orbit.vertical_axis == 17.5f);
    CHECK(orbit.vertical_axis_min == -10.0f);
    CHECK(orbit.vertical_axis_max == 45.0f);
    CHECK(orbit.radial_axis == 1.0f);
    CHECK(orbit.position_damping == Vector3{1.0f, 1.0f, 1.0f});
    CHECK(entity.Read<VirtualCameraFollow>().follow_offset == Vector3{0.0f, 0.0f, -10.0f});
    CHECK(entity.Read<VirtualCameraFollow>().position_damping == Vector3{1.0f, 1.0f, 1.0f});
    CHECK(entity.Read<VirtualCameraLookAt>().look_at_offset == Vector3{0.0f, 0.0f, 0.0f});
}
