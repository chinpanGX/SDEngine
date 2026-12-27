#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include <DirectXMath.h>
#include <doctest/doctest.h>

#include "Asset/AssetRegistry.h"
#include "Common/TestFiles.h"
#include "Runtime/PhysicsMaterialLibrary.h"
#include "Scene/Light.h"
#include "Scene/Physics/PhysicsTestScene.h"
#include "Scene/SceneLoader.h"

// 物理の見本のシーン（Physics.scene）の中身と動き。Physics Material は、Runtime.exe と同じ PhysicsMaterialLibrary
// で読む。
namespace
{
    using SDEngine::Vector3;
    using namespace SDEngine::Tests;
    namespace Asset = SDEngine::Asset;
    namespace Scn = SDEngine::Scene;

    constexpr std::array<std::string_view, 3> STACK_NAMES{"Stacked Box 1", "Stacked Box 2", "Stacked Box 3"};
    constexpr std::array<std::string_view, 5> MOVING_NAMES{"Sliding Box", "Stacked Box 1", "Stacked Box 2",
                                                           "Stacked Box 3", "Bouncing Ball"};

    // メンバは、後のものが前のものを使う。並びを変えない。
    struct PhysicsDemo
    {
        PhysicsDemo()
            : project_root(FindRepositoryRoot() / "Samples" / "Demo"), registry(ScanProject(this->project_root)),
              library(this->registry, this->project_root)
        {
            const std::string bytes = ReadAllBytes(this->project_root / "Assets" / "Scenes" / "Physics.scene");
            REQUIRE(Scn::LoadSceneYaml(this->test.GetScene(), bytes).has_value());

            // 参照が切れていると既定の値に落ちる。動きの数字が合わない前に、ここで分かるようにする。
            const auto bouncy = this->library.Find(this->Find("Bouncing Ball").Read<Scn::SphereCollider>().material);
            REQUIRE(bouncy.bounciness == doctest::Approx(0.8f));
            const auto ice = this->library.Find(this->Find("Sliding Box").Read<Scn::BoxCollider>().material);
            REQUIRE(ice.dynamic_friction == doctest::Approx(0.1f));
        }

        static Asset::AssetRegistry ScanProject(const std::filesystem::path& root)
        {
            Asset::AssetRegistry scanned;
            scanned.Scan(root);
            return scanned;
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

        [[nodiscard]] Vector3 GetPosition(std::string_view name)
        {
            return this->test.World(this->Find(name));
        }

        std::filesystem::path project_root;
        Asset::AssetRegistry registry;
        SDEngine::PhysicsMaterialLibrary library;
        PhysicsTestScene test;
    };
}

TEST_CASE("demo physics scene: has the five kinds of objects")
{
    PhysicsDemo demo;
    for (const std::string_view name : {"Main Camera", "Directional Light", "Floor", "Slope"})
    {
        CHECK_FALSE(demo.Find(name).Has<Scn::Rigidbody>());
    }
    for (const std::string_view name : MOVING_NAMES)
    {
        CHECK(demo.Find(name).Has<Scn::Rigidbody>());
    }
    int rigidbody_count = 0;
    demo.test.GetScene().ForEach<Scn::Rigidbody>([&](Scn::Entity) { ++rigidbody_count; });
    CHECK(rigidbody_count == 5);
}

TEST_CASE("demo physics scene: the light shines down on the objects")
{
    PhysicsDemo demo;
    const Scn::Entity entity = demo.Find("Directional Light");
    const Scn::Light& light = entity.Read<Scn::Light>();
    CHECK(light.type == Scn::LightType::Directional);
    CHECK(light.intensity == 20000.0f);
    CHECK(light.shadow_type == Scn::ShadowType::SoftShadows);

    // 拡大が 1 なので、行列の 3 行目が、回転した +Z の向きになる。
    const DirectX::XMFLOAT4X4 matrix = demo.test.WorldMatrix(entity);
    CHECK(IsNear(Vector3{matrix._31, matrix._32, matrix._33}, Vector3{-0.321f, -0.766f, 0.557f}, 0.001f));
}

TEST_CASE("demo physics scene: the ball bounces")
{
    PhysicsDemo demo;
    const Scn::Entity ball = demo.Find("Bouncing Ball");
    float max_speed = 0.0f;
    for (int step = 0; step < 100; ++step)
    {
        demo.test.Step();
        max_speed = std::max(max_speed, demo.test.GetVelocity(ball).linear.y);
    }
    CHECK(max_speed >= 7.6f);
    CHECK(max_speed <= 8.4f);
}

TEST_CASE("demo physics scene: the box slides down the slope")
{
    PhysicsDemo demo;
    const Vector3 start = demo.GetPosition("Sliding Box");
    demo.test.Step(50);
    const Vector3 end = demo.GetPosition("Sliding Box");
    const float distance = GetLength({end.x - start.x, end.y - start.y, end.z - start.z});
    CHECK(distance >= 1.10f);
    CHECK(distance <= 1.35f);
    CHECK(end.y < start.y);
}

TEST_CASE("demo physics scene: the stack stands")
{
    PhysicsDemo demo;
    demo.test.Step(250);
    float height = 0.5f;
    for (const std::string_view name : STACK_NAMES)
    {
        INFO("name: ", std::string(name));
        CHECK(IsNear(demo.GetPosition(name), Vector3{-3.0f, height, 0.0f}, 0.03f));
        height += 1.0f;
    }
}

TEST_CASE("demo physics scene: everything stays on the floor")
{
    PhysicsDemo demo;
    demo.test.Step(250);
    for (const std::string_view name : MOVING_NAMES)
    {
        const Vector3 position = demo.GetPosition(name);
        INFO("name: ", std::string(name));
        CHECK(position.y > 0.0f);
        CHECK(std::abs(position.x) < 12.0f);
        CHECK(std::abs(position.z) < 12.0f);
    }
}
