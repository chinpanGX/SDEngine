#include <chrono>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/AssetRegistry.h"
#include "Common/AllocationCounter.h"
#include "Common/TestFiles.h"
#include "Runtime/PhysicsMaterialLibrary.h"
#include "Scene/Physics/PhysicsTestScene.h"

namespace
{
    using SDEngine::AssetRef;
    using SDEngine::PhysicsMaterialLibrary;
    using SDEngine::Quaternion;
    using SDEngine::Vector3;
    using namespace SDEngine::Scene;
    using namespace SDEngine::Tests;
    namespace Asset = SDEngine::Asset;
    namespace Physics = SDEngine::Physics;

    constexpr std::string_view ICE_GUID = "11111111111111111111111111111111";
    constexpr std::string_view RUBBER_GUID = "22222222222222222222222222222222";
    constexpr int MINIMUM = 2;

    AssetRef MakeRef(std::string_view guid)
    {
        const auto parsed = Asset::AssetGuid::Parse(guid);
        REQUIRE(parsed.has_value());
        return AssetRef{.guid = parsed->GetGuid(), .file_id = 13400000};
    }

    // 2 つの摩擦に同じ値を書く。
    std::string MaterialYaml(float friction, int friction_combine = 0)
    {
        return std::format("%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!134 &13400000\nPhysicsMaterial:\n"
                           "  m_Name: Test\n  m_DynamicFriction: {0}\n  m_StaticFriction: {0}\n  m_Bounciness: 0\n"
                           "  m_FrictionCombine: {1}\n  m_BounceCombine: 0\n",
                           friction, friction_combine);
    }

    // 一時フォルダのプロジェクト。壊すときにフォルダを消す。
    struct TemporaryProject
    {
        TemporaryProject() : root(MakeTemporaryDirectory())
        {
        }

        ~TemporaryProject()
        {
            std::error_code error;
            std::filesystem::remove_all(this->root, error);
        }

        TemporaryProject(const TemporaryProject&) = delete;
        TemporaryProject& operator=(const TemporaryProject&) = delete;

        // 書きかけの中身を監視に見せないように、Assets の外に書いてから移す。
        void Write(std::string_view path, std::string_view text) const
        {
            const std::filesystem::path target = this->root / path;
            std::filesystem::create_directories(target.parent_path());
            const std::filesystem::path staged = this->root / "staged.tmp";
            {
                std::ofstream file(staged, std::ios::binary);
                file << text;
            }
            std::filesystem::rename(staged, target);
        }

        void WriteMaterial(std::string_view path, std::string_view guid, std::string_view yaml) const
        {
            this->Write(path, yaml);
            this->Write(std::string(path) + ".meta",
                        std::format("fileFormatVersion: 2\nguid: {}\nNativeFormatImporter:\n"
                                    "  mainObjectFileID: 13400000\n",
                                    guid));
        }

        std::filesystem::path root;
    };

    // seconds のあいだ Update をくり返す。1 回でも真なら、そこでやめて真を返す。
    bool UpdateFor(PhysicsMaterialLibrary& library, double seconds)
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
        while (std::chrono::steady_clock::now() < deadline)
        {
            if (library.Update())
            {
                return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return false;
    }

    Quaternion RotationZ(float degrees)
    {
        const float half = degrees * 3.14159265f / 360.0f;
        return {0.0f, 0.0f, std::sin(half), std::cos(half)};
    }

    // 上面が y = 0 の床（Material は空）と、(0, 0.5, 0) の箱。箱の Material は material。
    Entity AddFloorAndBox(PhysicsTestScene& test, const AssetRef& material)
    {
        static_cast<void>(test.AddFloor());
        const Entity box = test.Create("Box", {0.0f, 0.5f, 0.0f});
        BoxCollider collider;
        collider.material = material;
        box.Add(collider);
        box.Add(Rigidbody{});
        return box;
    }
}

TEST_CASE("physics material library: reload changes the value")
{
    const TemporaryProject project;
    project.WriteMaterial("Assets/Ice.physicMaterial", ICE_GUID, MaterialYaml(0.25f));
    Asset::AssetRegistry registry;
    registry.Scan(project.root);
    PhysicsMaterialLibrary library(registry, project.root);
    REQUIRE(library.StartWatching().has_value());
    const AssetRef ice = MakeRef(ICE_GUID);

    CHECK(library.Find(ice).dynamic_friction == 0.25f);
    CHECK(library.GetRevision() == 1);

    project.Write("Assets/Ice.physicMaterial", MaterialYaml(0.5f));
    REQUIRE(UpdateFor(library, 5.0));
    CHECK(library.Find(ice).dynamic_friction == 0.5f);
    CHECK(library.Find(ice).static_friction == 0.5f);
    CHECK(library.GetRevision() == 2);

    project.Write("Assets/Ice.physicMaterial", MaterialYaml(0.5f));
    CHECK_FALSE(UpdateFor(library, 0.4));
    CHECK(library.GetRevision() == 2);
}

TEST_CASE("physics material library: broken file keeps the last value")
{
    const TemporaryProject project;
    project.WriteMaterial("Assets/Ice.physicMaterial", ICE_GUID, MaterialYaml(0.25f));
    Asset::AssetRegistry registry;
    registry.Scan(project.root);
    PhysicsMaterialLibrary library(registry, project.root);
    REQUIRE(library.StartWatching().has_value());
    const AssetRef ice = MakeRef(ICE_GUID);
    REQUIRE(library.Find(ice).dynamic_friction == 0.25f);
    const PhysicsLogCapture log;

    project.Write("Assets/Ice.physicMaterial", "PhysicsMaterial:\n  m_FrictionCombine: 4\n");
    CHECK_FALSE(UpdateFor(library, 0.4));
    // 同じ壊れた中身をもう 1 回書いても、警告は増えない。
    project.Write("Assets/Ice.physicMaterial", "PhysicsMaterial:\n  m_FrictionCombine: 4\n");
    CHECK_FALSE(UpdateFor(library, 0.4));

    CHECK(library.Find(ice).dynamic_friction == 0.25f);
    CHECK(library.GetRevision() == 1);
    CHECK(log.warnings.size() == 1);
}

TEST_CASE("physics material library: a new asset is found after the table changes")
{
    const TemporaryProject project;
    std::filesystem::create_directories(project.root / "Assets");
    Asset::AssetRegistry registry;
    registry.Scan(project.root);
    PhysicsMaterialLibrary library(registry, project.root);
    const AssetRef ice = MakeRef(ICE_GUID);
    const PhysicsLogCapture log;

    CHECK(library.Find(ice) == Physics::SurfaceMaterial{});
    CHECK(library.Find(ice) == Physics::SurfaceMaterial{});
    CHECK(library.GetRevision() == 1);
    CHECK(log.warnings.size() == 1);

    project.WriteMaterial("Assets/Ice.physicMaterial", ICE_GUID, MaterialYaml(0.25f));
    // 表が古いあいだは、見つからない。
    CHECK_FALSE(library.Update());
    REQUIRE(registry.Rescan());
    CHECK(library.Update());
    CHECK(library.Find(ice).dynamic_friction == 0.25f);
    CHECK(library.GetRevision() == 2);
    CHECK(log.warnings.size() == 1);
}

TEST_CASE("physics material library: moved and removed assets")
{
    const TemporaryProject project;
    project.WriteMaterial("Assets/A/Ice.physicMaterial", ICE_GUID, MaterialYaml(0.25f));
    std::filesystem::create_directories(project.root / "Assets/B");
    Asset::AssetRegistry registry;
    registry.Scan(project.root);
    PhysicsMaterialLibrary library(registry, project.root);
    REQUIRE(library.StartWatching().has_value());
    const AssetRef ice = MakeRef(ICE_GUID);
    REQUIRE(library.Find(ice).dynamic_friction == 0.25f);
    const PhysicsLogCapture log;

    std::filesystem::rename(project.root / "Assets/A/Ice.physicMaterial", project.root / "Assets/B/Ice.physicMaterial");
    std::filesystem::rename(project.root / "Assets/A/Ice.physicMaterial.meta",
                            project.root / "Assets/B/Ice.physicMaterial.meta");
    CHECK_FALSE(UpdateFor(library, 0.4));
    REQUIRE(registry.Rescan());
    CHECK_FALSE(library.Update());
    CHECK(library.Find(ice).dynamic_friction == 0.25f);
    CHECK(library.GetRevision() == 1);
    CHECK(log.warnings.empty());

    project.Write("Assets/B/Ice.physicMaterial", MaterialYaml(0.5f));
    REQUIRE(UpdateFor(library, 5.0));
    CHECK(library.Find(ice).dynamic_friction == 0.5f);
    CHECK(library.GetRevision() == 2);

    std::filesystem::remove(project.root / "Assets/B/Ice.physicMaterial");
    std::filesystem::remove(project.root / "Assets/B/Ice.physicMaterial.meta");
    REQUIRE(registry.Rescan());
    CHECK(library.Update());
    for (int index = 0; index < 4; ++index)
    {
        CHECK_FALSE(library.Update());
    }
    CHECK(library.Find(ice) == Physics::SurfaceMaterial{});
    CHECK(library.GetRevision() == 3);
    CHECK(log.warnings.size() == 1);
}

TEST_CASE("physics material library: works without watching")
{
    const TemporaryProject project;
    Asset::AssetRegistry registry;
    const PhysicsLogCapture log;
    {
        PhysicsMaterialLibrary library(registry, project.root);
        CHECK(GetPhysicsMaterialProvider() == &library);
        CHECK_FALSE(library.StartWatching().has_value());
        CHECK(library.Find(AssetRef{}) == Physics::SurfaceMaterial{});
        CHECK_FALSE(library.Update());
        CHECK(log.warnings.empty());
    }
    CHECK(GetPhysicsMaterialProvider() == nullptr);
}

TEST_CASE("physics system: material reference reaches the contact")
{
    const TemporaryProject project;
    project.WriteMaterial("Assets/Ice.physicMaterial", ICE_GUID, MaterialYaml(0.0f, MINIMUM));
    Asset::AssetRegistry registry;
    registry.Scan(project.root);
    const PhysicsMaterialLibrary library(registry, project.root);

    PhysicsTestScene test;
    const Quaternion rotation = RotationZ(20.0f);
    const Entity slope = test.Create("Slope", {}, rotation);
    BoxCollider slope_collider;
    slope_collider.size = {20.0f, 1.0f, 20.0f};
    slope.Add(slope_collider);
    // 坂の中心から上面までが 0.5、箱の中心までがもう 0.5。
    const Vector3 normal{-std::sin(20.0f * 3.14159265f / 180.0f), std::cos(20.0f * 3.14159265f / 180.0f), 0.0f};
    const Vector3 start_a{normal.x, normal.y, -3.0f};
    const Vector3 start_b{normal.x, normal.y, 3.0f};
    const Entity box_a = test.Create("A", start_a, rotation);
    BoxCollider collider_a;
    collider_a.material = MakeRef(ICE_GUID);
    box_a.Add(collider_a);
    box_a.Add(Rigidbody{});
    const Entity box_b = test.Create("B", start_b, rotation);
    box_b.Add(BoxCollider{});
    box_b.Add(Rigidbody{});

    test.Step(50);

    const Vector3 a = test.World(box_a);
    const Vector3 b = test.World(box_b);
    // 摩擦 0 の距離は 9.81 × sin 20 度 × 0.02² × 50 × 51 / 2 = 1.71。
    const float moved_a = GetLength({a.x - start_a.x, a.y - start_a.y, a.z - start_a.z});
    CHECK(moved_a >= 1.54f);
    CHECK(moved_a <= 1.88f);
    CHECK(GetLength({b.x - start_b.x, b.y - start_b.y, b.z - start_b.z}) < 0.01f);
}

TEST_CASE("physics system: material file change applies on the next step")
{
    const TemporaryProject project;
    project.WriteMaterial("Assets/Ice.physicMaterial", ICE_GUID, MaterialYaml(0.0f, MINIMUM));
    Asset::AssetRegistry registry;
    registry.Scan(project.root);
    PhysicsMaterialLibrary library(registry, project.root);
    REQUIRE(library.StartWatching().has_value());

    PhysicsTestScene test;
    const Entity box = AddFloorAndBox(test, MakeRef(ICE_GUID));
    test.Step();
    const Physics::BodyId body = test.Body(box);
    test.SetVelocity(box, {2.0f, 0.0f, 0.0f});
    test.Step(10);
    CHECK(std::abs(test.GetVelocity(box).linear.x - 2.0f) <= 0.03f);

    project.Write("Assets/Ice.physicMaterial", MaterialYaml(0.5f, MINIMUM));
    REQUIRE(UpdateFor(library, 5.0));
    test.Step();

    // 1 刻みに減る速さは、摩擦 × 9.81 × 0.02。
    CHECK(std::abs(test.GetVelocity(box).linear.x - 1.9f) <= 0.03f);
    CHECK(test.Body(box) == body);
}

TEST_CASE("physics system: material field change applies on the next step")
{
    const TemporaryProject project;
    project.WriteMaterial("Assets/Ice.physicMaterial", ICE_GUID, MaterialYaml(0.0f, MINIMUM));
    project.WriteMaterial("Assets/Rubber.physicMaterial", RUBBER_GUID, MaterialYaml(0.2f, MINIMUM));
    Asset::AssetRegistry registry;
    registry.Scan(project.root);
    const PhysicsMaterialLibrary library(registry, project.root);

    PhysicsTestScene test;
    const Entity box = AddFloorAndBox(test, MakeRef(ICE_GUID));
    test.Step();
    const Physics::BodyId body = test.Body(box);
    test.SetVelocity(box, {2.0f, 0.0f, 0.0f});
    test.Step(10);
    CHECK(std::abs(test.GetVelocity(box).linear.x - 2.0f) <= 0.015f);

    box.Get<BoxCollider>().material = MakeRef(RUBBER_GUID);
    test.Step();
    CHECK(std::abs(test.GetVelocity(box).linear.x - 1.96f) <= 0.015f);

    // 空にすると、既定の 0.6 に戻る。
    box.Get<BoxCollider>().material = {};
    test.Step();
    CHECK(std::abs(test.GetVelocity(box).linear.x - 1.84f) <= 0.015f);
    CHECK(test.Body(box) == body);
    CHECK(library.GetRevision() == 1);
}

TEST_CASE("physics system: steady steps with materials do not allocate")
{
    const TemporaryProject project;
    project.WriteMaterial("Assets/Ice.physicMaterial", ICE_GUID, MaterialYaml(0.5f));
    project.WriteMaterial("Assets/Rubber.physicMaterial", RUBBER_GUID, MaterialYaml(0.7f));
    Asset::AssetRegistry registry;
    registry.Scan(project.root);
    PhysicsMaterialLibrary library(registry, project.root);
    REQUIRE(library.StartWatching().has_value());
    const AssetRef materials[2] = {MakeRef(ICE_GUID), MakeRef(RUBBER_GUID)};

    PhysicsTestScene test;
    const Entity floor = test.AddFloor();
    floor.Get<BoxCollider>().material = materials[0];
    Rigidbody kinematic;
    kinematic.is_kinematic = true;
    floor.Add(kinematic);
    std::vector<Entity> boxes;
    for (int row = 0; row < 10; ++row)
    {
        for (int column = 0; column < 10; ++column)
        {
            const Entity box = test.AddBox(
                "Box", {static_cast<float>(column) * 1.5f - 6.75f, 0.5f + static_cast<float>(row) * 1.01f, 0.0f});
            box.Get<BoxCollider>().material = materials[(row + column) % 2];
            boxes.push_back(box);
        }
    }
    test.Step(60);

    std::vector<Physics::BodyId> bodies;
    for (const Entity box : boxes)
    {
        bodies.push_back(test.Body(box));
    }
    Physics::PhysicsWorld& world = test.GetWorld();
    // 眠らないように、毎刻み小さな速度を与える。1 回目は、数える前に回す。
    const auto step = [&] {
        for (const Physics::BodyId body : bodies)
        {
            world.SetBodyVelocity(body, Physics::BodyVelocity{{0.0f, 0.05f, 0.0f}, {}});
        }
        static_cast<void>(library.Update());
        test.Step();
    };
    step();
    const uint64_t before = GetThreadAllocationCount();
    for (int index = 0; index < 100; ++index)
    {
        step();
    }
    const uint64_t after = GetThreadAllocationCount();
    uint32_t sleeping = 0;
    for (const Physics::BodyId body : bodies)
    {
        sleeping += world.IsBodySleeping(body) ? 1u : 0u;
    }
    CHECK(sleeping == 0);
    INFO("確保の回数: ", after - before);
#ifdef NDEBUG
    // Debug では、標準ライブラリの検査が確保するので、Release だけで数える。
    CHECK(after == before);
#endif
}
