#include <cmath>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include <doctest/doctest.h>

#include "Common/TestFiles.h"
#include "Scene/Camera.h"
#include "Scene/Light.h"
#include "Scene/MeshFilter.h"
#include "Scene/Physics/BoxCollider.h"
#include "Scene/Physics/CharacterController.h"
#include "Scene/Physics/PhysicsTestScene.h"
#include "Scene/Physics/Rigidbody.h"
#include "Scene/SceneLoader.h"

// Character Controller の見本のシーン（CharacterController.scene）の中身。
namespace
{
    using SDEngine::Vector3;
    using namespace SDEngine::Tests;
    namespace Scn = SDEngine::Scene;

    constexpr float TOLERANCE = 0.0001f;

    struct CharacterDemo
    {
        CharacterDemo()
        {
            const std::filesystem::path path =
                FindRepositoryRoot() / "Samples" / "Demo" / "Assets" / "Scenes" / "CharacterController.scene";
            REQUIRE(Scn::LoadSceneYaml(this->test.GetScene(), ReadAllBytes(path)).has_value());
        }

        [[nodiscard]] Scn::Entity Find(std::string_view name)
        {
            std::optional<Scn::Entity> found;
            this->test.GetScene().ForEach<Scn::EntityInfo>([&](Scn::Entity entity) {
                if (entity.Read<Scn::EntityInfo>().name == name)
                {
                    found = entity;
                }
            });
            INFO("name: ", std::string(name));
            REQUIRE(found.has_value());
            return *found;
        }

        // 位置と拡大が合い、Cube の見た目と Box Collider を持つか。
        void CheckBox(std::string_view name, const Vector3& position, const Vector3& scale)
        {
            CAPTURE(std::string(name));
            const Scn::Entity entity = this->Find(name);
            CHECK(IsNear(entity.Read<Scn::Transform>().local_position, position, TOLERANCE));
            CHECK(IsNear(entity.Read<Scn::Transform>().local_scale, scale, TOLERANCE));
            CHECK(entity.Has<Scn::MeshFilter>());
            REQUIRE(entity.Has<Scn::BoxCollider>());
            CHECK_FALSE(entity.Read<Scn::BoxCollider>().is_trigger);
        }

        // 既定の値の Character Controller と、Collider の無い子の Sphere を 2 つ持つか。
        void CheckCharacter(std::string_view name, const Vector3& position)
        {
            CAPTURE(std::string(name));
            const Scn::Entity entity = this->Find(name);
            CHECK(IsNear(entity.Read<Scn::Transform>().local_position, position, TOLERANCE));
            REQUIRE(entity.Has<Scn::CharacterController>());
            const Scn::CharacterController& controller = entity.Read<Scn::CharacterController>();
            const Scn::CharacterController defaults;
            CHECK(controller.enabled);
            CHECK(controller.slope_limit == defaults.slope_limit);
            CHECK(controller.step_offset == defaults.step_offset);
            CHECK(controller.skin_width == defaults.skin_width);
            CHECK(controller.radius == defaults.radius);
            CHECK(controller.height == defaults.height);

            int child_count = 0;
            float child_y_sum = 0.0f;
            this->test.GetScene().ForEach<Scn::Parent>([&](Scn::Entity child) {
                if (child.Read<Scn::Parent>().parent != entity.GetGuid())
                {
                    return;
                }
                ++child_count;
                child_y_sum += std::abs(child.Read<Scn::Transform>().local_position.y);
                CHECK(child.Has<Scn::MeshFilter>());
                CHECK_FALSE(child.Has<Scn::BoxCollider>());
                CHECK_FALSE(child.Has<Scn::SphereCollider>());
            });
            CHECK(child_count == 2);
            CHECK(IsNear(child_y_sum, 1.0f, TOLERANCE));
        }

        PhysicsLogCapture log;
        PhysicsTestScene test;
    };
}

TEST_CASE("character demo: the sample scene has the described parts")
{
    CharacterDemo demo;
    const Scn::Entity camera = demo.Find("Main Camera");
    CHECK(camera.Has<Scn::Camera>());
    CHECK(IsNear(camera.Read<Scn::Transform>().local_position, {0.0f, 7.0f, -14.0f}, TOLERANCE));
    const Scn::Entity light = demo.Find("Directional Light");
    CHECK(light.Has<Scn::Light>());
    CHECK(IsNear(light.Read<Scn::Transform>().local_position, {0.0f, 10.0f, 0.0f}, TOLERANCE));

    demo.CheckBox("Floor", {0.0f, -0.5f, 0.0f}, {24.0f, 1.0f, 24.0f});
    demo.CheckBox("Slope 30", {-7.0f, 0.5f, 3.0f}, {3.0f, 0.5f, 6.0f});
    demo.CheckBox("Slope 60", {-3.0f, 0.5f, 3.0f}, {3.0f, 0.5f, 6.0f});
    demo.CheckBox("Low Step", {2.0f, 0.125f, 3.0f}, {3.0f, 0.25f, 3.0f});
    demo.CheckBox("High Step", {6.0f, 0.4f, 3.0f}, {3.0f, 0.8f, 3.0f});
    demo.CheckBox("Box", {9.5f, 0.5f, 0.0f}, {1.0f, 1.0f, 1.0f});
    CHECK(demo.Find("Box").Has<Scn::Rigidbody>());
    CHECK_FALSE(demo.Find("Floor").Has<Scn::Rigidbody>());
    // 坂は、X の回転 -30 度と -60 度。
    CHECK(IsNearRotation(demo.Find("Slope 30").Read<Scn::Transform>().local_rotation,
                         AxisAngle({1.0f, 0.0f, 0.0f}, -30.0f), TOLERANCE));
    CHECK(IsNearRotation(demo.Find("Slope 60").Read<Scn::Transform>().local_rotation,
                         AxisAngle({1.0f, 0.0f, 0.0f}, -60.0f), TOLERANCE));

    const Scn::Entity trigger = demo.Find("Trigger");
    CHECK(IsNear(trigger.Read<Scn::Transform>().local_position, {0.0f, 1.0f, -3.0f}, TOLERANCE));
    CHECK(IsNear(trigger.Read<Scn::Transform>().local_scale, {2.0f, 2.0f, 2.0f}, TOLERANCE));
    REQUIRE(trigger.Has<Scn::BoxCollider>());
    CHECK(trigger.Read<Scn::BoxCollider>().is_trigger);
    // 描かない。
    CHECK_FALSE(trigger.Has<Scn::MeshFilter>());

    demo.CheckCharacter("Player", {0.0f, 1.1f, -5.0f});
    demo.CheckCharacter("Walker", {2.0f, 1.1f, -1.0f});

    // 物理の部品が使えない値なら、刻みで警告が出る。
    demo.test.Step(3);
    CHECK(demo.log.warnings.empty());
    CHECK(demo.log.errors.empty());
}
