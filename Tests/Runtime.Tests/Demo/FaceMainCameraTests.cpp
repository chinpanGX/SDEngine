#include <array>
#include <cmath>
#include <optional>

#include <doctest/doctest.h>

#include "Common/TestGuid.h"
#include "Core/Math.h"
#include "Core/TaskScheduler.h"
#include "FaceMainCamera.h"
#include "Scene/Camera.h"
#include "Scene/EntityInfo.h"
#include "Scene/LocalToWorld.h"
#include "Scene/PlayController.h"
#include "Scene/PlayInput.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"
#include "Scene/Transform.h"
#include "Scene/TransformSystem.h"

// 名前の板のスクリプトは、板の表（-Z の側）を Main Camera へ向ける。
namespace
{
    using SDEngine::Float3;
    using SDEngine::Quaternion;
    using SDEngine::Vector3;
    using SDEngine::Scene::Entity;
    using SDEngine::Scene::Transform;
    using SDEngine::Tests::TestGuid;

    // 自己登録された FaceMainCameraSystem だけを、ランタイムと同じ SystemRunner で 1 フレームずつ回す（再生中）。
    struct FaceFixture
    {
        FaceFixture()
        {
            const auto desc = SDEngine::Scene::SystemRegistry::Get().Find("FaceMainCameraSystem");
            REQUIRE(desc.has_value());
            CHECK(desc->get().timing == SDEngine::FrameTiming::Simulation);
            CHECK(desc->get().run_mode == SDEngine::Scene::SystemRunMode::PlayingOnly);
            std::array<SDEngine::Scene::SystemDesc, 1> table = {desc->get()};
            // 順番の相手のシステムは、ここでは回さない。
            table[0].before.clear();
            table[0].after.clear();
            const auto schedule = SDEngine::Scene::BuildSchedule(table);
            REQUIRE(schedule.has_value());
            this->runner.emplace(*schedule);
            this->controller.SetState(SDEngine::Scene::PlayState::Playing);
            this->plate = *this->scene.CreateEntity(TestGuid(1));
            this->plate->Add(Transform{.local_position = {0.0f, 2.0f, 0.0f}});
            this->plate->Add(SDEngine::Scene::FaceMainCamera{});
        }

        Entity AddCamera(uint32_t id, const Vector3& position, std::optional<Entity> parent = std::nullopt)
        {
            Entity entity = *this->scene.CreateEntity(TestGuid(id));
            entity.Add(SDEngine::Scene::Camera{});
            entity.Add(SDEngine::Scene::EntityInfo{.tag_string = "MainCamera"});
            entity.Add(Transform{.local_position = position});
            if (parent)
            {
                REQUIRE(this->scene.SetParent(entity, *parent, 0).has_value());
            }
            return entity;
        }

        // update_transforms は、前のフレームの TransformSystem の代わり。
        void Run(bool update_transforms = true)
        {
            if (update_transforms)
            {
                SDEngine::Scene::UpdateTransforms(this->scene);
            }
            this->scheduler.BeginFrame();
            this->play_input.play_state = this->controller.GetState();
            this->runner->Run(this->scene, this->controller.BeginFrame(), &this->play_input);
        }

        // 板の +Z の向き（ワールド）。
        [[nodiscard]] Float3 Forward() const
        {
            const Quaternion q = this->plate->Read<Transform>().local_rotation;
            const SDEngine::Matrix4x4 rotation = SDEngine::MakeRotation(SDEngine::Float4{q.x, q.y, q.z, q.w});
            return {rotation.m[2][0], rotation.m[2][1], rotation.m[2][2]};
        }

        [[nodiscard]] Quaternion Rotation() const
        {
            return this->plate->Read<Transform>().local_rotation;
        }

        SDEngine::TaskScheduler scheduler;
        std::optional<SDEngine::Scene::SystemRunner> runner;
        SDEngine::Scene::Scene scene;
        SDEngine::Scene::PlayController controller;
        SDEngine::Scene::PlayInput play_input;
        std::optional<Entity> plate;
    };

    void CheckForward(const Float3& actual, const Float3& expected)
    {
        CHECK(std::abs(actual.x - expected.x) <= 0.001f);
        CHECK(std::abs(actual.y - expected.y) <= 0.001f);
        CHECK(std::abs(actual.z - expected.z) <= 0.001f);
    }
}

TEST_CASE("face main camera: turns the front to the camera")
{
    FaceFixture fixture;

    SUBCASE("camera without a parent")
    {
        fixture.AddCamera(2, {3.0f, 2.0f, -4.0f});
    }
    SUBCASE("camera under a moved parent")
    {
        Entity parent = *fixture.scene.CreateEntity(TestGuid(3));
        parent.Add(Transform{.local_position = {3.0f, 0.0f, 0.0f}});
        fixture.AddCamera(2, {0.0f, 2.0f, -4.0f}, parent);
    }

    fixture.Run();
    // 板 (0, 2, 0) からカメラ (3, 2, -4) へは (0.6, 0, -0.8)。+Z は、その逆を向く。
    CheckForward(fixture.Forward(), {-0.6f, 0.0f, 0.8f});
}

TEST_CASE("face main camera: missing camera and same position")
{
    FaceFixture fixture;
    const Quaternion start = fixture.Rotation();

    SUBCASE("no main camera")
    {
        fixture.Run();
        CHECK(fixture.Rotation() == start);
    }
    SUBCASE("camera without LocalToWorld")
    {
        const Entity camera = fixture.AddCamera(2, {3.0f, 2.0f, -4.0f});
        REQUIRE_FALSE(camera.Has<SDEngine::Scene::LocalToWorld>());
        fixture.Run(false);
        CHECK(fixture.Rotation() == start);
    }
    SUBCASE("same position")
    {
        fixture.AddCamera(2, {0.0f, 2.0f, 0.0f});
        fixture.Run();
        CHECK(fixture.Rotation() == start);
    }
    SUBCASE("straight above")
    {
        fixture.AddCamera(2, {0.0f, 12.0f, 0.0f});
        fixture.Run();
        CHECK(fixture.Rotation() == start);
    }
    SUBCASE("inside the limit")
    {
        fixture.AddCamera(2, {0.01f, 12.0f, 0.0f});
        fixture.Run();
        CHECK(fixture.Rotation() == start);
    }
    SUBCASE("outside the limit")
    {
        // 向きと +Y の内積の絶対値は 0.99955。
        fixture.AddCamera(2, {0.3f, 12.0f, 0.0f});
        fixture.Run();
        CHECK(fixture.Rotation() != start);
    }

    const Quaternion result = fixture.Rotation();
    CHECK_FALSE((std::isnan(result.x) || std::isnan(result.y) || std::isnan(result.z) || std::isnan(result.w)));
}
