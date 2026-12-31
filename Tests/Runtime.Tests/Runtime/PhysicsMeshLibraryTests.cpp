#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/AssetRegistry.h"
#include "Asset/BuiltinAssets.h"
#include "Common/AllocationCounter.h"
#include "Common/TestFiles.h"
#include "Runtime/PhysicsMeshLibrary.h"
#include "Scene/Physics/MeshCollider.h"
#include "Scene/Physics/PhysicsQueries.h"
#include "Scene/Physics/PhysicsTestScene.h"

namespace
{
    using SDEngine::AssetRef;
    using SDEngine::PhysicsMeshLibrary;
    using SDEngine::Quaternion;
    using SDEngine::Vector3;
    using namespace SDEngine::Scene;
    using namespace SDEngine::Tests;
    namespace Asset = SDEngine::Asset;

    constexpr std::string_view FLOOR_GUID = "33333333333333333333333333333333";
    constexpr std::string_view OTHER_GUID = "44444444444444444444444444444444";
    constexpr int64_t MESH_FILE_ID = 4300000;
    constexpr Vector3 ONE{1.0f, 1.0f, 1.0f};
    constexpr Vector3 DOWN{0.0f, -1.0f, 0.0f};

    AssetRef MakeRef(std::string_view guid, int64_t file_id = MESH_FILE_ID)
    {
        const auto parsed = Asset::AssetGuid::Parse(guid);
        REQUIRE(parsed.has_value());
        return AssetRef{.guid = parsed->GetGuid(), .file_id = file_id};
    }

    AssetRef BuiltinRef(std::string_view name)
    {
        for (const Asset::BuiltinAssetInfo& info : Asset::BuiltinAssets::GetAssets())
        {
            if (info.name == name)
            {
                return AssetRef{.guid = Asset::BuiltinAssets::GetGuid().GetGuid(), .file_id = info.file_id};
            }
        }
        FAIL("no builtin mesh has this name");
        return {};
    }

    // 4 つの頂点と、三角形 2 枚の添字。half が 0 なら、つぶれた三角形だけになる。
    // glTF は右手系。上から見て反時計回りが表。
    std::string FloorBin(float height, float half = 5.0f)
    {
        const std::array<float, 12> positions = {-half, height, half,  half,  height, half,
                                                 half,  height, -half, -half, height, -half};
        const std::array<uint16_t, 6> indices = {0, 1, 2, 0, 2, 3};
        std::string bytes(sizeof(positions) + sizeof(indices), '\0');
        std::memcpy(bytes.data(), positions.data(), sizeof(positions));
        std::memcpy(bytes.data() + sizeof(positions), indices.data(), sizeof(indices));
        return bytes;
    }

    // FloorBin と同じ並びで、三角形 2 枚を重ねたもの。下は y = 0 で水平、上は z = 5 の辺を共有して、
    // 反対の端が y = 4 に上がる。どちらも表が上。真ん中を下へ通る線は、上（y = 2）と下（y = 0）の両方の表に当たる。
    std::string StackedBin()
    {
        const std::array<float, 12> positions = {-5.0f, 0.0f, 5.0f,  5.0f, 0.0f, 5.0f,
                                                 0.0f,  0.0f, -5.0f, 0.0f, 4.0f, -5.0f};
        const std::array<uint16_t, 6> indices = {0, 1, 2, 0, 1, 3};
        std::string bytes(sizeof(positions) + sizeof(indices), '\0');
        std::memcpy(bytes.data(), positions.data(), sizeof(positions));
        std::memcpy(bytes.data() + sizeof(positions), indices.data(), sizeof(indices));
        return bytes;
    }

    // index_count が 0 なら、添字の無いメッシュ。
    std::string FloorGltf(std::string_view bin_name = "floor.bin", int index_count = 6, int vertex_count = 4)
    {
        const std::string indices = index_count > 0 ? R"(,"indices":1)" : "";
        return std::format(
            R"({{"asset":{{"version":"2.0"}},"scene":0,"scenes":[{{"nodes":[0]}}],"nodes":[{{"name":"n","mesh":0}}],)"
            R"("meshes":[{{"name":"floor","primitives":[{{"attributes":{{"POSITION":0}}{}}}]}}],)"
            R"("accessors":[{{"bufferView":0,"componentType":5126,"count":{},"type":"VEC3",)"
            R"("min":[-5,-100,-5],"max":[5,100,5]}},)"
            R"({{"bufferView":1,"componentType":5123,"count":{},"type":"SCALAR"}}],)"
            R"("bufferViews":[{{"buffer":0,"byteOffset":0,"byteLength":48}},)"
            R"({{"buffer":0,"byteOffset":48,"byteLength":12}}],)"
            R"("buffers":[{{"byteLength":60,"uri":"{}"}}]}})",
            indices, vertex_count, index_count > 0 ? index_count : 6, bin_name);
    }

    std::string FloorMeta(std::string_view guid, int64_t file_id = MESH_FILE_ID)
    {
        return std::format("fileFormatVersion: 2\nguid: {}\nModelImporter:\n  subAssets:\n  - type: Mesh\n"
                           "    name: floor\n    fileID: {}\n",
                           guid, file_id);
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
        void Write(std::string_view path, std::string_view bytes) const
        {
            const std::filesystem::path target = this->root / path;
            std::filesystem::create_directories(target.parent_path());
            const std::filesystem::path staged = this->root / "staged.tmp";
            {
                std::ofstream file(staged, std::ios::binary);
                file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
            }
            std::filesystem::rename(staged, target);
        }

        // Assets/floor.gltf、floor.bin、floor.gltf.meta。
        void WriteFloor(float height, float half = 5.0f) const
        {
            this->Write("Assets/floor.bin", FloorBin(height, half));
            this->Write("Assets/floor.gltf", FloorGltf());
            this->Write("Assets/floor.gltf.meta", FloorMeta(FLOOR_GUID));
        }

        std::filesystem::path root;
    };

    // seconds のあいだ Update をくり返す。1 回でも真なら、そこでやめて真を返す。
    bool UpdateFor(PhysicsMeshLibrary& library, double seconds)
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

    Quaternion RotationY(float degrees)
    {
        const float half = degrees * 3.14159265f / 360.0f;
        return {0.0f, std::sin(half), 0.0f, std::cos(half)};
    }

    Entity AddMesh(PhysicsTestScene& test, const std::string& name, const AssetRef& mesh, const Vector3& position,
                   const Quaternion& rotation = {}, const Vector3& scale = ONE)
    {
        const Entity entity = test.Create(name, position, rotation, scale);
        MeshCollider collider;
        collider.mesh = mesh;
        entity.Add(collider);
        return entity;
    }

    // 原点の上から下へ飛ばした線が当たった高さ。
    std::optional<float> FloorHeight(PhysicsTestScene& test)
    {
        const auto hit = Raycast(test.GetScene(), Vector3{1.0f, 50.0f, 2.0f}, DOWN);
        return hit ? std::optional<float>(hit->point.y) : std::nullopt;
    }
}

TEST_CASE("physics mesh library: 100 colliders share one shape")
{
    const Asset::AssetRegistry registry;
    PhysicsMeshLibrary library(registry, {});
    PhysicsTestScene test;
    const Vector3 scale{2.0f, 0.5f, 3.0f};
    const Entity parent = test.Create("Parent", {0.0f, 0.0f, 500.0f}, RotationY(33.0f));
    for (int index = 0; index < 100; ++index)
    {
        const Vector3 position{static_cast<float>(index) * 10.0f, 0.0f, 0.0f};
        const Quaternion rotation = RotationY(static_cast<float>(index) * 7.3f);
        if (index % 4 == 0)
        {
            const Entity child = test.CreateChild(parent, std::format("Child{}", index), position, rotation, scale);
            MeshCollider collider;
            collider.mesh = BuiltinRef("Cube");
            child.Add(collider);
        }
        else
        {
            static_cast<void>(
                AddMesh(test, std::format("Mesh{}", index), BuiltinRef("Cube"), position, rotation, scale));
        }
    }

    test.Step(2);

    CHECK(library.GetShapeCount() == 1);
    // 形が体に入っている。
    CHECK(Raycast(test.GetScene(), Vector3{10.0f, 50.0f, 0.0f}, DOWN).has_value());
}

TEST_CASE("physics mesh library: convex and scale make other shapes")
{
    const Asset::AssetRegistry registry;
    PhysicsMeshLibrary library(registry, {});
    const AssetRef cube = BuiltinRef("Cube");
    const Vector3 mirrored{-1.0f, 1.0f, 1.0f};

    const auto a = library.Find(cube, false, ONE);
    const auto b = library.Find(cube, true, ONE);
    const auto c = library.Find(cube, false, mirrored);
    const auto d = library.Find(cube, true, mirrored);

    REQUIRE(a != nullptr);
    REQUIRE(b != nullptr);
    REQUIRE(c != nullptr);
    REQUIRE(d != nullptr);
    CHECK(library.GetShapeCount() == 4);
    CHECK(library.Find(cube, false, ONE) == a);
    CHECK(library.Find(cube, true, mirrored) == d);
    // 丸めの差は、同じ形にする。
    CHECK(library.Find(cube, false, Vector3{1.000001f, 0.999999f, 1.0f}) == a);
    CHECK(library.GetShapeCount() == 4);
}

TEST_CASE("physics mesh library: unused shapes are dropped")
{
    const Asset::AssetRegistry registry;
    PhysicsMeshLibrary library(registry, {});
    const AssetRef cube = BuiltinRef("Cube");

    for (int frame = 0; frame < 100; ++frame)
    {
        const float size = 1.0f + static_cast<float>(frame) * 0.1f;
        // 体は、次の形を引くまで前の形を持つ。
        const auto held = library.Find(cube, false, Vector3{size, size, size});
        REQUIRE(held != nullptr);
        static_cast<void>(library.Update());
        CHECK(library.GetShapeCount() <= 2);
    }
    static_cast<void>(library.Update());
    static_cast<void>(library.Update());
    CHECK(library.GetShapeCount() == 0);
}

TEST_CASE("physics mesh library: meshes without triangles")
{
    const TemporaryProject project;
    // つぶれた三角形だけのメッシュ。
    project.WriteFloor(0.0f, 0.0f);
    // 添字が無く、点が 2 つのメッシュ。三角形を 1 つも作れない。
    project.Write("Assets/points.bin", FloorBin(0.0f));
    project.Write("Assets/points.gltf", FloorGltf("points.bin", 0, 2));
    project.Write("Assets/points.gltf.meta", FloorMeta(OTHER_GUID));
    Asset::AssetRegistry registry;
    registry.Scan(project.root);
    PhysicsMeshLibrary library(registry, project.root);
    const PhysicsLogCapture log;

    for (int index = 0; index < 10; ++index)
    {
        CHECK(library.Find(MakeRef(FLOOR_GUID), false, ONE) == nullptr);
        CHECK(library.Find(MakeRef(OTHER_GUID), false, ONE) == nullptr);
        // 点が 1 か所に重なった Convex と、点が 2 つの Convex。
        CHECK(library.Find(MakeRef(FLOOR_GUID), true, ONE) == nullptr);
        CHECK(library.Find(MakeRef(OTHER_GUID), true, ONE) == nullptr);
    }

    CHECK(library.GetShapeCount() == 0);
    CHECK(log.Count("形を作れない", "floor.gltf") == 2);
    CHECK(log.Count("形を作れない", "points.gltf") == 2);
    CHECK(log.warnings.size() == 4);
    CHECK(log.errors.empty());

    // 体に入れても落ちない。
    PhysicsTestScene test;
    static_cast<void>(AddMesh(test, "Flat", MakeRef(FLOOR_GUID), {}));
    static_cast<void>(AddMesh(test, "Points", MakeRef(OTHER_GUID), {}));
    test.Step(3);
    CHECK_FALSE(FloorHeight(test).has_value());
}

TEST_CASE("physics mesh library: a failed shape warns once across frames")
{
    const TemporaryProject project;
    project.WriteFloor(0.0f, 0.0f);
    Asset::AssetRegistry registry;
    registry.Scan(project.root);
    PhysicsMeshLibrary library(registry, project.root);
    REQUIRE(library.StartWatching().has_value());
    const AssetRef floor = MakeRef(FLOOR_GUID);
    const PhysicsLogCapture log;

    for (int index = 0; index < 10; ++index)
    {
        CHECK(library.Find(floor, false, ONE) == nullptr);
        static_cast<void>(library.Update());
        // 刻みの無いフレーム。
        static_cast<void>(library.Update());
    }
    for (int index = 0; index < 20; ++index)
    {
        const float size = 2.0f + static_cast<float>(index);
        CHECK(library.Find(floor, false, Vector3{size, size, size}) == nullptr);
    }
    CHECK(library.Find(floor, false, ONE) == nullptr);
    CHECK(library.GetShapeCount() == 0);
    CHECK(log.Count("形を作れない") == 1);

    // 同じくつぶれた、別の中身。
    project.Write("Assets/floor.bin", FloorBin(3.0f, 0.0f));
    REQUIRE(UpdateFor(library, 5.0));
    CHECK(library.Find(floor, false, ONE) == nullptr);
    CHECK(library.Find(floor, false, ONE) == nullptr);
    CHECK(library.GetShapeCount() == 0);
    CHECK(log.Count("形を作れない") == 2);
}

TEST_CASE("physics mesh library: missing and broken meshes")
{
    const TemporaryProject project;
    project.WriteFloor(0.0f);
    project.Write("Assets/broken.gltf", "{ not a glTF");
    project.Write("Assets/broken.gltf.meta", FloorMeta(OTHER_GUID));
    Asset::AssetRegistry registry;
    registry.Scan(project.root);
    PhysicsMeshLibrary library(registry, project.root);
    const PhysicsLogCapture log;
    const AssetRef unknown = MakeRef("55555555555555555555555555555555");

    for (int index = 0; index < 5; ++index)
    {
        CHECK(library.Find(AssetRef{}, false, ONE) == nullptr);
        CHECK(log.warnings.empty());
    }
    for (int index = 0; index < 5; ++index)
    {
        CHECK(library.Find(unknown, false, ONE) == nullptr);
    }
    CHECK(log.warnings.size() == 1);
    for (int index = 0; index < 5; ++index)
    {
        CHECK(library.Find(MakeRef(FLOOR_GUID, 999), false, ONE) == nullptr);
    }
    CHECK(log.warnings.size() == 2);
    for (int index = 0; index < 5; ++index)
    {
        CHECK(library.Find(MakeRef(OTHER_GUID), false, ONE) == nullptr);
        static_cast<void>(library.Update());
    }
    CHECK(log.warnings.size() == 3);
    CHECK(library.GetShapeCount() == 0);
    // 同じファイルの、ある fileID は引ける。
    CHECK(library.Find(MakeRef(FLOOR_GUID), false, ONE) != nullptr);

    PhysicsTestScene test;
    static_cast<void>(AddMesh(test, "Unknown", unknown, {}));
    static_cast<void>(AddMesh(test, "NoFileId", MakeRef(FLOOR_GUID, 999), {}));
    static_cast<void>(AddMesh(test, "Broken", MakeRef(OTHER_GUID), {}));
    static_cast<void>(AddMesh(test, "Empty", AssetRef{}, {}));
    test.Step(3);
    CHECK_FALSE(FloorHeight(test).has_value());
    CHECK(log.warnings.size() == 3);
}

TEST_CASE("physics mesh library: a changed file rebuilds the shape")
{
    const TemporaryProject project;
    project.WriteFloor(0.0f);
    Asset::AssetRegistry registry;
    registry.Scan(project.root);
    PhysicsMeshLibrary library(registry, project.root);
    REQUIRE(library.StartWatching().has_value());
    PhysicsTestScene test;
    static_cast<void>(AddMesh(test, "Floor", MakeRef(FLOOR_GUID), {}));
    test.Step();
    REQUIRE(FloorHeight(test).has_value());
    CHECK(IsNear(*FloorHeight(test), 0.0f, 0.001f));

    SUBCASE("the .bin")
    {
        project.Write("Assets/floor.bin", FloorBin(2.0f));
        REQUIRE(UpdateFor(library, 5.0));
        test.Step();
        REQUIRE(FloorHeight(test).has_value());
        CHECK(IsNear(*FloorHeight(test), 2.0f, 0.001f));
    }

    SUBCASE("the .gltf")
    {
        project.Write("Assets/high.bin", FloorBin(3.0f));
        // 自分の .gltf でない知らせは、読み直しても同じ中身。捨てる形も無い。
        static_cast<void>(UpdateFor(library, 0.3));
        project.Write("Assets/floor.gltf", FloorGltf("high.bin"));
        REQUIRE(UpdateFor(library, 5.0));
        test.Step();
        REQUIRE(FloorHeight(test).has_value());
        CHECK(IsNear(*FloorHeight(test), 3.0f, 0.001f));
    }

    SUBCASE("the .meta")
    {
        // fileID が変わると、前の参照は引けない。
        project.Write("Assets/floor.gltf.meta", FloorMeta(FLOOR_GUID, 4300002));
        REQUIRE(UpdateFor(library, 5.0));
        test.Step();
        CHECK_FALSE(FloorHeight(test).has_value());
    }
}

TEST_CASE("physics mesh library: a broken file keeps the last shape")
{
    const TemporaryProject project;
    project.WriteFloor(0.0f);
    Asset::AssetRegistry registry;
    registry.Scan(project.root);
    PhysicsMeshLibrary library(registry, project.root);
    REQUIRE(library.StartWatching().has_value());
    PhysicsTestScene test;
    static_cast<void>(AddMesh(test, "Floor", MakeRef(FLOOR_GUID), {}));
    test.Step();
    REQUIRE(FloorHeight(test).has_value());
    const PhysicsLogCapture log;

    project.Write("Assets/floor.gltf", "{ not a glTF");
    CHECK_FALSE(UpdateFor(library, 0.5));
    test.Step();
    REQUIRE(FloorHeight(test).has_value());
    CHECK(IsNear(*FloorHeight(test), 0.0f, 0.001f));
    CHECK(log.Count("読めない", "前の形") == 1);

    project.Write("Assets/floor.bin", FloorBin(2.0f));
    project.Write("Assets/floor.gltf", FloorGltf());
    REQUIRE(UpdateFor(library, 5.0));
    test.Step();
    REQUIRE(FloorHeight(test).has_value());
    CHECK(IsNear(*FloorHeight(test), 2.0f, 0.001f));

    std::filesystem::remove(project.root / "Assets/floor.gltf.meta");
    REQUIRE(registry.Rescan());
    CHECK(library.Update());
    test.Step();
    CHECK_FALSE(FloorHeight(test).has_value());
    CHECK(log.Count("GUID の表から消えた") == 1);
    test.Step(3);
    CHECK(log.Count("GUID の表から消えた") == 1);
}

TEST_CASE("mesh collider: a box rests on a glTF floor")
{
    const TemporaryProject project;
    project.WriteFloor(0.0f);
    Asset::AssetRegistry registry;
    registry.Scan(project.root);
    PhysicsMeshLibrary library(registry, project.root);
    PhysicsTestScene test;
    static_cast<void>(AddMesh(test, "Floor", MakeRef(FLOOR_GUID), {}));
    const Entity box = test.AddBox("Box", {0.0f, 5.0f, 0.0f});

    test.Step(200);

    CHECK(IsNear(test.World(box).y, 0.5f, 0.02f));
    CHECK(GetLength(test.GetVelocity(box).linear) < 0.01f);
}

TEST_CASE("mesh collider: one collider gives one hit across another collider")
{
    const TemporaryProject project;
    project.Write("Assets/floor.bin", StackedBin());
    project.Write("Assets/floor.gltf", FloorGltf());
    project.Write("Assets/floor.gltf.meta", FloorMeta(FLOOR_GUID));
    Asset::AssetRegistry registry;
    registry.Scan(project.root);
    PhysicsMeshLibrary library(registry, project.root);
    PhysicsTestScene test;
    const Entity stacked = AddMesh(test, "Stacked", MakeRef(FLOOR_GUID), {});
    // 2 枚の三角形の間に置く。距離の順に並べると、同じ Collider の 2 つの当たりが隣り合わなくなる。
    const Entity between = test.Create("Between", {0.0f, 1.0f, 0.0f});
    BoxCollider box;
    box.size = {0.5f, 0.5f, 0.5f};
    between.Add(box);
    test.Step();

    std::array<RaycastHit, 8> hits;
    const uint32_t count = RaycastAll(test.GetScene(), Vector3{0.0f, 10.0f, 0.0f}, DOWN, hits);
    REQUIRE(count == 2);
    CHECK(hits[0].collider == stacked.GetGuid());
    CHECK(IsNear(hits[0].distance, 8.0f, 0.001f));
    CHECK(hits[1].collider == between.GetGuid());
    CHECK(IsNear(hits[1].distance, 8.75f, 0.001f));
}

TEST_CASE("mesh collider: rays hit the front face only")
{
    const TemporaryProject project;
    project.WriteFloor(0.0f);
    Asset::AssetRegistry registry;
    registry.Scan(project.root);
    PhysicsMeshLibrary library(registry, project.root);
    PhysicsTestScene test;
    const Entity floor = AddMesh(test, "Floor", MakeRef(FLOOR_GUID), {});
    const Entity plane = AddMesh(test, "Plane", BuiltinRef("Plane"), {100.0f, 0.0f, 0.0f});
    const Entity cube = AddMesh(test, "Cube", BuiltinRef("Cube"), {200.0f, 0.0f, 0.0f});
    test.Step();
    const Vector3 up{0.0f, 1.0f, 0.0f};

    const auto floor_front = Raycast(test.GetScene(), Vector3{1.0f, 10.0f, 2.0f}, DOWN);
    REQUIRE(floor_front.has_value());
    CHECK(floor_front->collider == floor.GetGuid());
    CHECK(IsNear(floor_front->normal, up, 0.001f));
    CHECK_FALSE(Raycast(test.GetScene(), Vector3{1.0f, -10.0f, 2.0f}, up).has_value());

    const auto plane_front = Raycast(test.GetScene(), Vector3{101.0f, 10.0f, 2.0f}, DOWN);
    REQUIRE(plane_front.has_value());
    CHECK(plane_front->collider == plane.GetGuid());
    CHECK(IsNear(plane_front->normal, up, 0.001f));
    CHECK_FALSE(Raycast(test.GetScene(), Vector3{101.0f, -10.0f, 2.0f}, up).has_value());

    const auto cube_front = Raycast(test.GetScene(), Vector3{210.0f, 0.1f, 0.2f}, Vector3{-1.0f, 0.0f, 0.0f});
    REQUIRE(cube_front.has_value());
    CHECK(cube_front->collider == cube.GetGuid());
    CHECK(IsNear(cube_front->normal, Vector3{1.0f, 0.0f, 0.0f}, 0.001f));
    CHECK(IsNear(cube_front->point.x, 200.5f, 0.001f));
    // 中からは、どの面も裏。
    CHECK_FALSE(Raycast(test.GetScene(), Vector3{200.0f, 0.1f, 0.2f}, Vector3{1.0f, 0.0f, 0.0f}).has_value());
}

TEST_CASE("mesh collider: rays hit the front face only when mirrored")
{
    const TemporaryProject project;
    // x が -1 から 4、高さ 1 の面。原点について対称でないので、符号を捨てると位置がずれる。
    const std::array<float, 12> positions = {-1.0f, 1.0f, 5.0f,  4.0f,  1.0f, 5.0f,
                                             4.0f,  1.0f, -5.0f, -1.0f, 1.0f, -5.0f};
    std::string bin = FloorBin(0.0f);
    std::memcpy(bin.data(), positions.data(), sizeof(positions));
    project.Write("Assets/floor.bin", bin);
    project.Write("Assets/floor.gltf", FloorGltf());
    project.Write("Assets/floor.gltf.meta", FloorMeta(FLOOR_GUID));
    Asset::AssetRegistry registry;
    registry.Scan(project.root);
    PhysicsMeshLibrary library(registry, project.root);

    // 面の上の点 (3, 1, 0) と、面の外の点 (-3, 1, 0) に拡大を掛けた位置で調べる。
    const auto check = [](PhysicsTestScene& test, const Vector3& scale) {
        CAPTURE(scale.x);
        CAPTURE(scale.y);
        CAPTURE(scale.z);
        const float side = scale.y < 0.0f ? -1.0f : 1.0f;
        const Vector3 front{0.0f, side, 0.0f};
        const Vector3 back{0.0f, -side, 0.0f};
        const Vector3 inside{3.0f * scale.x, scale.y, 0.0f};
        const Vector3 outside{-3.0f * scale.x, scale.y, 0.0f};
        const auto hit = Raycast(test.GetScene(), Vector3{inside.x, inside.y + side * 10.0f, 0.0f}, back);
        REQUIRE(hit.has_value());
        CHECK(IsNear(hit->point, inside, 0.001f));
        CHECK(IsNear(hit->normal, front, 0.001f));
        CHECK_FALSE(Raycast(test.GetScene(), Vector3{inside.x, inside.y - side * 10.0f, 0.0f}, front).has_value());
        CHECK_FALSE(Raycast(test.GetScene(), Vector3{outside.x, outside.y + side * 10.0f, 0.0f}, back).has_value());
    };

    const std::array<Vector3, 6> scales = {Vector3{1.0f, 1.0f, 1.0f},    Vector3{-1.0f, 1.0f, 1.0f},
                                           Vector3{1.0f, -1.0f, 1.0f},   Vector3{1.0f, 1.0f, -1.0f},
                                           Vector3{-1.0f, -1.0f, -1.0f}, Vector3{-2.0f, 1.0f, 3.0f}};
    for (const Vector3& scale : scales)
    {
        PhysicsTestScene test;
        static_cast<void>(AddMesh(test, "Floor", MakeRef(FLOOR_GUID), {}, {}, scale));
        test.Step();
        check(test, scale);
    }

    SUBCASE("a mirrored parent")
    {
        PhysicsTestScene test;
        const Vector3 scale{-1.0f, 1.0f, 1.0f};
        const Entity parent = test.Create("Parent", {}, {}, scale);
        const Entity child = test.CreateChild(parent, "Floor", {});
        MeshCollider collider;
        collider.mesh = MakeRef(FLOOR_GUID);
        child.Add(collider);
        test.Step();
        check(test, scale);
    }
}

TEST_CASE("mesh collider: steady steps do not allocate")
{
    const Asset::AssetRegistry registry;
    PhysicsMeshLibrary library(registry, {});
    PhysicsTestScene test;
    static_cast<void>(AddMesh(test, "Floor", BuiltinRef("Plane"), {}, {}, Vector3{10.0f, 1.0f, 10.0f}));
    for (int index = 0; index < 10; ++index)
    {
        const Entity body =
            test.Create(std::format("Body{}", index), {static_cast<float>(index) * 3.0f - 15.0f, 1.0f, 0.0f});
        MeshCollider collider;
        collider.mesh = BuiltinRef("Cube");
        collider.convex = true;
        body.Add(collider);
        body.Add(Rigidbody{});
    }
    std::array<RaycastHit, 8> hits;
    uint32_t hit_count = 0;
    const auto step = [&] {
        static_cast<void>(library.Update());
        test.Step();
        hit_count = RaycastAll(test.GetScene(), Vector3{-15.0f, 10.0f, 0.0f}, DOWN, hits);
    };
    for (int index = 0; index < 200; ++index)
    {
        step();
    }
    REQUIRE(hit_count == 2);

    const uint64_t before = GetThreadAllocationCount();
    for (int index = 0; index < 100; ++index)
    {
        step();
    }
    const uint64_t after = GetThreadAllocationCount();

    CHECK(hit_count == 2);
    CHECK(library.GetShapeCount() == 2);
    INFO("確保の回数: ", after - before);
#ifdef NDEBUG
    // Debug では、標準ライブラリの検査が確保するので、Release だけで数える。
    CHECK(after == before);
#endif
}
