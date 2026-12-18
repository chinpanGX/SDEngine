#include <array>
#include <cmath>
#include <numbers>
#include <optional>

#include <doctest/doctest.h>

#include "Common/TestGuid.h"
#include "Core/TaskScheduler.h"
#include "Scene/Camera.h"
#include "Scene/CameraBlendMath.h"
#include "Scene/CameraBrain.h"
#include "Scene/EntityInfo.h"
#include "Scene/PlayController.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"
#include "Scene/Transform.h"
#include "Scene/VirtualCamera.h"

// 仮想カメラと Brain。Brain は、有効な仮想カメラのうち Priority の最も高いものの位置と向きを Camera に書く。
// 期待値は、仕様の式を double でそのまま計算する。
namespace
{
    using SDEngine::Quaternion;
    using SDEngine::Vector3;
    using SDEngine::Scene::Camera;
    using SDEngine::Scene::CameraBlendStyle;
    using SDEngine::Scene::CameraBrain;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::EntityInfo;
    using SDEngine::Scene::Transform;
    using SDEngine::Scene::VirtualCamera;
    using SDEngine::Tests::TestGuid;

    constexpr double TOLERANCE = 1e-5;
    constexpr float FRAME_SECONDS = 0.5f;

    // 仕様の形ごとの重みの式。
    double ExpectedWeight(CameraBlendStyle style, double t)
    {
        switch (style)
        {
        case CameraBlendStyle::Linear:
            return t;
        case CameraBlendStyle::EaseInOut:
            return 3.0 * t * t - 2.0 * t * t * t;
        case CameraBlendStyle::EaseIn:
            return -0.6 * t * t * t + 0.2 * t * t + 1.4 * t;
        case CameraBlendStyle::EaseOut:
            return -0.6 * t * t * t + 1.6 * t * t;
        case CameraBlendStyle::HardIn:
            return t * t * t;
        case CameraBlendStyle::HardOut:
            return t * t * t - 3.0 * t * t + 3.0 * t;
        case CameraBlendStyle::Cut:
            return 1.0;
        }
        return t;
    }

    constexpr std::array<CameraBlendStyle, 6> BLENDED_STYLES = {
        CameraBlendStyle::EaseInOut, CameraBlendStyle::EaseIn,  CameraBlendStyle::EaseOut,
        CameraBlendStyle::HardIn,    CameraBlendStyle::HardOut, CameraBlendStyle::Linear,
    };

    // Y 軸まわりに degrees 回す。
    Quaternion YawRotation(double degrees)
    {
        const double half = degrees * std::numbers::pi / 360.0;
        return Quaternion{0.0f, static_cast<float>(std::sin(half)), 0.0f, static_cast<float>(std::cos(half))};
    }

    // 自己登録された CameraBrainSystem を、ランタイムと同じ SystemRunner で 1 フレームずつ回す。
    struct BrainFixture
    {
        explicit BrainFixture(bool playing = true)
        {
            const auto desc = SDEngine::Scene::SystemRegistry::Get().Find("CameraBrainSystem");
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
            if (playing)
            {
                this->controller.SetState(SDEngine::Scene::PlayState::Playing);
            }
        }

        Entity AddVirtualCamera(uint32_t id, int32_t priority, const Vector3& position, const Quaternion& rotation = {},
                                bool active = true)
        {
            Entity entity = *this->scene.CreateEntity(TestGuid(id));
            entity.Add(Transform{.local_position = position, .local_rotation = rotation});
            entity.Add(EntityInfo{.is_active = active});
            entity.Add(VirtualCamera{.priority = priority});
            return entity;
        }

        Entity AddBrainCamera(uint32_t id, CameraBlendStyle style, float seconds = 2.0f)
        {
            Entity entity = *this->scene.CreateEntity(TestGuid(id));
            entity.Add(Transform{.local_position = Vector3{9.0f, 9.0f, 9.0f}});
            entity.Add(Camera{});
            entity.Add(CameraBrain{.default_blend_style = style, .default_blend_time = seconds});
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

    void SetActive(Entity entity, bool active)
    {
        entity.Get<EntityInfo>().is_active = active;
    }

    void CheckPosition(const Vector3& actual, const Vector3& expected)
    {
        CHECK(std::abs(actual.x - expected.x) <= TOLERANCE);
        CHECK(std::abs(actual.y - expected.y) <= TOLERANCE);
        CHECK(std::abs(actual.z - expected.z) <= TOLERANCE);
    }

    void CheckRotation(const Quaternion& actual, const Quaternion& expected)
    {
        CHECK(std::abs(actual.x - expected.x) <= TOLERANCE);
        CHECK(std::abs(actual.y - expected.y) <= TOLERANCE);
        CHECK(std::abs(actual.z - expected.z) <= TOLERANCE);
        CHECK(std::abs(actual.w - expected.w) <= TOLERANCE);
    }
}

TEST_CASE("CameraBrain: the Camera takes the highest priority virtual camera, the later activated on a tie")
{
    BrainFixture fixture;
    const Entity camera = fixture.AddBrainCamera(1, CameraBlendStyle::Cut);
    fixture.AddVirtualCamera(2, 1, Vector3{1.0f, 0.0f, 0.0f});
    const Entity high = fixture.AddVirtualCamera(3, 5, Vector3{2.0f, 0.0f, 0.0f}, YawRotation(30.0));
    const Entity tie = fixture.AddVirtualCamera(4, 5, Vector3{3.0f, 0.0f, 0.0f}, YawRotation(60.0), false);

    fixture.Run();
    CheckPosition(camera.Read<Transform>().local_position, Vector3{2.0f, 0.0f, 0.0f});
    CheckRotation(camera.Read<Transform>().local_rotation, YawRotation(30.0));

    SetActive(tie, true);
    fixture.Run();
    CheckPosition(camera.Read<Transform>().local_position, Vector3{3.0f, 0.0f, 0.0f});
    CheckRotation(camera.Read<Transform>().local_rotation, YawRotation(60.0));

    // 有効にし直すと、あとで有効になったものになる。
    SetActive(high, false);
    fixture.Run();
    SetActive(high, true);
    fixture.Run();
    CheckPosition(camera.Read<Transform>().local_position, Vector3{2.0f, 0.0f, 0.0f});
}

TEST_CASE("CameraBrain: blend weights after a switch follow the curve of each style")
{
    for (const CameraBlendStyle style : BLENDED_STYLES)
    {
        CAPTURE(static_cast<int>(style));
        BrainFixture fixture;
        const Entity camera = fixture.AddBrainCamera(1, style, 2.0f);
        fixture.AddVirtualCamera(2, 10, Vector3{0.0f, 0.0f, 0.0f});
        Entity next = fixture.AddVirtualCamera(3, 0, Vector3{1.0f, 0.0f, 0.0f}, YawRotation(90.0));
        fixture.Run();
        CheckPosition(camera.Read<Transform>().local_position, Vector3{0.0f, 0.0f, 0.0f});

        // 替わったフレームが経過 0。そのあと 1 フレーム 0.5 秒（時間 2 秒の 0.25）ずつ進む。
        next.Get<VirtualCamera>().priority = 20;
        fixture.Run();
        CheckPosition(camera.Read<Transform>().local_position, Vector3{0.0f, 0.0f, 0.0f});
        for (const double t : {0.25, 0.5})
        {
            CAPTURE(t);
            fixture.Run();
            const double weight = ExpectedWeight(style, t);
            CHECK(std::abs(SDEngine::Scene::BlendWeight(style, static_cast<float>(t)) - weight) <= TOLERANCE);
            CheckPosition(camera.Read<Transform>().local_position, Vector3{static_cast<float>(weight), 0.0f, 0.0f});
            CheckRotation(camera.Read<Transform>().local_rotation, YawRotation(90.0 * weight));
        }

        // 時間が過ぎたら、新しい仮想カメラそのものになる。
        fixture.Run();
        fixture.Run();
        CheckPosition(camera.Read<Transform>().local_position, Vector3{1.0f, 0.0f, 0.0f});
        CheckRotation(camera.Read<Transform>().local_rotation, YawRotation(90.0));
    }
}

TEST_CASE("CameraBrain: a Cut blend moves to the new virtual camera on the switching frame")
{
    BrainFixture fixture;
    const Entity camera = fixture.AddBrainCamera(1, CameraBlendStyle::Cut, 2.0f);
    fixture.AddVirtualCamera(2, 10, Vector3{0.0f, 0.0f, 0.0f});
    Entity next = fixture.AddVirtualCamera(3, 0, Vector3{4.0f, 5.0f, 6.0f}, YawRotation(45.0));
    fixture.Run();

    next.Get<VirtualCamera>().priority = 20;
    fixture.Run();
    CheckPosition(camera.Read<Transform>().local_position, Vector3{4.0f, 5.0f, 6.0f});
    CheckRotation(camera.Read<Transform>().local_rotation, YawRotation(45.0));
}

TEST_CASE("CameraBrain: the Camera transform does not change while stopped")
{
    BrainFixture fixture(false);
    const Entity camera = fixture.AddBrainCamera(1, CameraBlendStyle::Cut);
    fixture.AddVirtualCamera(2, 10, Vector3{1.0f, 2.0f, 3.0f}, YawRotation(30.0));
    const Transform before = camera.Read<Transform>();

    fixture.Run();
    fixture.Run();
    CHECK(camera.Read<Transform>().local_position == before.local_position);
    CHECK(camera.Read<Transform>().local_rotation == before.local_rotation);
}

TEST_CASE("CameraBrain: new components have the Cinemachine defaults")
{
    SDEngine::Scene::Scene scene;
    Entity entity = *scene.CreateEntity(TestGuid(1));
    entity.Add(VirtualCamera{});
    entity.Add(CameraBrain{});
    CHECK(entity.Read<VirtualCamera>().priority == 0);
    CHECK(entity.Read<CameraBrain>().default_blend_style == CameraBlendStyle::EaseInOut);
    CHECK(entity.Read<CameraBrain>().default_blend_time == 2.0f);
}
