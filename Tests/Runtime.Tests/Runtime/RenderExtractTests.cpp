#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/AssetRegistry.h"
#include "Asset/BuiltinAssets.h"
#include "Common/AllocationCounter.h"
#include "Common/TemporaryDirectory.h"
#include "Common/TestFiles.h"
#include "Common/TestGuid.h"
#include "Core/Math.h"
#include "RenderPipeline/RenderScene.h"
#include "Runtime/ModelLibrary.h"
#include "Runtime/RenderExtractSystem.h"
#include "Scene/Camera.h"
#include "Scene/EntityInfo.h"
#include "Scene/Light.h"
#include "Scene/MeshFilter.h"
#include "Scene/MeshRenderer.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"
#include "Scene/SkinBinding.h"
#include "Scene/SkinnedMeshRenderer.h"
#include "Scene/SkinningPoseSystem.h"
#include "Scene/SystemRegistry.h"
#include "Scene/Transform.h"
#include "Scene/TransformSystem.h"
#include "Scene/UI/UiRay.h"
#include "Scene/Volume.h"

using SDEngine::Tests::TestGuid;

namespace
{
    constexpr std::string_view MODEL_GUID = "0123456789abcdef0123456789abcdef";
    constexpr int64_t MESH_FILE_ID = 4300000;
    constexpr int64_t MATERIAL_FILE_ID = 2100000;

    std::string Base64(const std::vector<uint8_t>& bytes)
    {
        constexpr std::string_view TABLE = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::string text;
        for (size_t i = 0; i < bytes.size(); i += 3)
        {
            const uint32_t b0 = bytes[i];
            const uint32_t b1 = i + 1 < bytes.size() ? bytes[i + 1] : 0;
            const uint32_t b2 = i + 2 < bytes.size() ? bytes[i + 2] : 0;
            const uint32_t value = (b0 << 16) | (b1 << 8) | b2;
            text += TABLE[(value >> 18) & 63];
            text += TABLE[(value >> 12) & 63];
            text += i + 1 < bytes.size() ? TABLE[(value >> 6) & 63] : '=';
            text += i + 2 < bytes.size() ? TABLE[value & 63] : '=';
        }
        return text;
    }

    // 三角形 1 つ、メッシュ 1 つ（tri）、マテリアル 1 つ（paint）を、埋め込みのバッファで持つ glTF。
    std::string MakeGltf()
    {
        std::vector<uint8_t> buffer(44, 0);
        const std::array<float, 9> positions = {0, 0, 1, 1, 0, 1, 0, 1, 1};
        std::memcpy(buffer.data(), positions.data(), sizeof(positions));
        const std::array<uint16_t, 3> indices = {0, 1, 2};
        std::memcpy(buffer.data() + 36, indices.data(), sizeof(indices));
        return R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"name":"n","mesh":0}],)"
               R"("meshes":[{"name":"tri","primitives":[{"attributes":{"POSITION":0},"indices":1,"material":0}]}],)"
               R"("materials":[{"name":"paint"}],)"
               R"("accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[0,0,1],"max":[1,1,1]},)"
               R"({"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"}],)"
               R"("bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":6}],)"
               R"("buffers":[{"byteLength":44,"uri":"data:application/octet-stream;base64,)" +
               Base64(buffer) + R"("}]})";
    }

    std::string MakeMeta()
    {
        return "fileFormatVersion: 2\nguid: " + std::string(MODEL_GUID) +
               "\nModelImporter:\n  subAssets:\n  - type: Mesh\n    name: tri\n    fileID: 4300000\n"
               "  - type: Material\n    name: paint\n    fileID: 2100000\n";
    }

    void WriteFile(const std::filesystem::path& path, const std::string& text)
    {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream stream(path, std::ios::binary);
        stream << text;
    }

    SDEngine::AssetRef MeshRef()
    {
        return {.guid = *SDEngine::Guid::Parse(MODEL_GUID), .file_id = MESH_FILE_ID};
    }

    SDEngine::AssetRef MaterialRef()
    {
        return {.guid = *SDEngine::Guid::Parse(MODEL_GUID), .file_id = MATERIAL_FILE_ID};
    }

    // Assets/tri.gltf と .meta を持つ一時のプロジェクトと、その GUID の表、モデルの表。RenderExtractContext
    // に入力を置き、 壊すときに外す。
    class ExtractFixture
    {
      public:
        ExtractFixture()
        {
            const std::filesystem::path assets = this->directory.GetPath() / "Assets";
            WriteFile(assets / "tri.gltf", MakeGltf());
            WriteFile(assets / "tri.gltf.meta", MakeMeta());
            this->registry.Scan(this->directory.GetPath());
            this->models = std::make_unique<SDEngine::ModelLibrary>(this->registry, this->directory.GetPath());
            auto& context = SDEngine::GetRenderExtractContext();
            context.models = this->models.get();
            context.volume_profiles = nullptr;
            context.selection.clear();
            context.scene = {};
        }

        ~ExtractFixture()
        {
            auto& context = SDEngine::GetRenderExtractContext();
            context.models = nullptr;
            context.volume_profiles = nullptr;
            context.selection.clear();
            context.scene = {};
        }

        ExtractFixture(const ExtractFixture&) = delete;
        ExtractFixture& operator=(const ExtractFixture&) = delete;

        // 親 (1,2,3) の子 (0,0,5) に MeshFilter と MeshRenderer を付けたエンティティを作る。
        SDEngine::Scene::Entity AddMesh(uint32_t id, SDEngine::AssetRef mesh, std::vector<SDEngine::AssetRef> materials)
        {
            auto entity = *this->scene.CreateEntity(TestGuid(id));
            entity.Add(SDEngine::Scene::Transform{});
            entity.Add(SDEngine::Scene::MeshFilter{.mesh = mesh});
            entity.Add(SDEngine::Scene::MeshRenderer{.enabled = true, .materials = std::move(materials)});
            return entity;
        }

        void Run()
        {
            SDEngine::Scene::UpdateTransforms(this->scene);
            SDEngine::Scene::SystemContext context{this->scene, {}};
            this->system.Update(context);
        }

        [[nodiscard]] const SDEngine::RenderPipeline::RenderScene& Output() const
        {
            return SDEngine::GetRenderExtractContext().scene;
        }

        SDEngine::Tests::TemporaryDirectory directory;
        SDEngine::Asset::AssetRegistry registry;
        std::unique_ptr<SDEngine::ModelLibrary> models;
        SDEngine::Scene::Scene scene;
        SDEngine::RenderExtractSystem system;
    };
}

// ECS から RenderGraph への描画データ受け渡し
TEST_CASE("RenderExtractSystem is registered for the Presentation stage and always runs")
{
    const auto found = SDEngine::Scene::SystemRegistry::Get().Find("RenderExtractSystem");
    REQUIRE(found.has_value());
    CHECK(found->get().timing == SDEngine::FrameTiming::Presentation);
    CHECK(found->get().run_mode == SDEngine::Scene::SystemRunMode::Always);
}

TEST_CASE("RenderExtractSystem turns MeshFilter and MeshRenderer into a mesh item with the world matrix")
{
    ExtractFixture fixture;
    auto parent = *fixture.scene.CreateEntity(TestGuid(1));
    parent.Add(SDEngine::Scene::Transform{.local_position = {1.0f, 2.0f, 3.0f}});
    auto child = fixture.AddMesh(2, MeshRef(), {MaterialRef()});
    child.Get<SDEngine::Scene::Transform>().local_position = {0.0f, 0.0f, 5.0f};
    REQUIRE(fixture.scene.SetParent(child, parent, 0).has_value());

    fixture.Run();

    const auto& out = fixture.Output();
    REQUIRE(out.meshes.size() == 1);
    CHECK(out.meshes[0].model == 0);
    CHECK(out.meshes[0].mesh == 0);
    // 行ベクトルの並びで、移動は最後の行。親 (1,2,3) の子 (0,0,5) は (1,2,8)。
    CHECK(out.meshes[0].world.m[3][0] == doctest::Approx(1.0f));
    CHECK(out.meshes[0].world.m[3][1] == doctest::Approx(2.0f));
    CHECK(out.meshes[0].world.m[3][2] == doctest::Approx(8.0f));
    CHECK(out.meshes[0].world.m[0][0] == doctest::Approx(1.0f));
    REQUIRE(out.meshes[0].material_count == 1);
    const auto& material = out.materials[out.meshes[0].material_first];
    CHECK(material.model == 0);
    CHECK(material.material == 0);
}

TEST_CASE("RenderExtractSystem does not draw what cannot be drawn")
{
    ExtractFixture fixture;
    // 引ける: 描く。
    fixture.AddMesh(1, MeshRef(), {});
    // GUID の表に無いメッシュ、無参照、マテリアルの fileID を指したメッシュ: 描かない。
    fixture.AddMesh(2, {.guid = TestGuid(99), .file_id = MESH_FILE_ID}, {});
    fixture.AddMesh(3, {}, {});
    fixture.AddMesh(4, {.guid = *SDEngine::Guid::Parse(MODEL_GUID), .file_id = MATERIAL_FILE_ID}, {});
    fixture.AddMesh(5, {.guid = *SDEngine::Guid::Parse(MODEL_GUID), .file_id = 777}, {});
    // 無効な MeshRenderer、アクティブでないエンティティ、MeshFilter の無いエンティティ: 描かない。
    fixture.AddMesh(6, MeshRef(), {}).Get<SDEngine::Scene::MeshRenderer>().enabled = false;
    {
        auto inactive = fixture.AddMesh(7, MeshRef(), {});
        inactive.Add(SDEngine::Scene::EntityInfo{.name = "off", .is_active = false});
    }
    fixture.AddMesh(8, MeshRef(), {}).Remove<SDEngine::Scene::MeshFilter>();

    fixture.Run();

    CHECK(fixture.Output().meshes.size() == 1);
}

// ビューポート内オーバーレイ表示:選択アウトラインの対象。
TEST_CASE("RenderExtractSystem marks only the mesh items of the selected entities")
{
    ExtractFixture fixture;
    fixture.AddMesh(1, MeshRef(), {});
    fixture.AddMesh(2, MeshRef(), {});
    fixture.AddMesh(3, MeshRef(), {});
    SDEngine::GetRenderExtractContext().selection = {TestGuid(2), TestGuid(99)};

    fixture.Run();

    const auto& out = fixture.Output();
    REQUIRE(out.meshes.size() == 3);
    uint32_t selected_count = 0;
    for (const auto& item : out.meshes)
    {
        selected_count += item.selected ? 1 : 0;
    }
    CHECK(selected_count == 1);
    // ForEach の順は決まっていないので、どれが選ばれたかは、選択を空にして取り出し直した差で確かめる。
    SDEngine::GetRenderExtractContext().selection.clear();
    fixture.Run();
    for (const auto& item : fixture.Output().meshes)
    {
        CHECK_FALSE(item.selected);
    }
}

// クリック選択:ID バッファに書く番号。メッシュ、光、カメラ、Volume が、エンティティの番号を持つ。
TEST_CASE("RenderExtractSystem gives every mesh, light, camera and Volume the pick id of its entity")
{
    ExtractFixture fixture;
    const auto mesh = fixture.AddMesh(1, MeshRef(), {});
    auto light = *fixture.scene.CreateEntity(TestGuid(2));
    light.Add(SDEngine::Scene::Transform{});
    light.Add(SDEngine::Scene::Light{});
    auto camera = *fixture.scene.CreateEntity(TestGuid(3));
    camera.Add(SDEngine::Scene::Transform{});
    camera.Add(SDEngine::Scene::Camera{});
    auto volume = *fixture.scene.CreateEntity(TestGuid(4));
    volume.Add(SDEngine::Scene::Transform{});
    volume.Add(SDEngine::Scene::Volume{});

    fixture.Run();

    const auto& out = fixture.Output();
    REQUIRE(out.meshes.size() == 1);
    REQUIRE(out.lights.size() == 1);
    REQUIRE(out.cameras.size() == 1);
    REQUIRE(out.volumes.size() == 1);
    CHECK(out.meshes[0].entity_index == mesh.GetPickId());
    CHECK(out.lights[0].entity_index == light.GetPickId());
    CHECK(out.cameras[0].entity_index == camera.GetPickId());
    CHECK(out.volumes[0].entity_index == volume.GetPickId());
    // 0 は無しの印。どの番号も 0 でなく、重ならない。
    const std::array<uint32_t, 4> indices = {out.meshes[0].entity_index, out.lights[0].entity_index,
                                             out.cameras[0].entity_index, out.volumes[0].entity_index};
    for (uint32_t i = 0; i < indices.size(); ++i)
    {
        CHECK(indices[i] != 0u);
        for (uint32_t j = i + 1; j < indices.size(); ++j)
        {
            CHECK(indices[i] != indices[j]);
        }
    }
    // 番号から、元のエンティティの GUID を引ける（Picking が使う対応表）。
    const auto found = fixture.scene.FindEntityByPickId(out.lights[0].entity_index);
    REQUIRE(found.has_value());
    CHECK(found->GetGuid() == TestGuid(2));
}

TEST_CASE("an unresolved or empty material reference falls back to the material of the mesh")
{
    ExtractFixture fixture;
    fixture.AddMesh(1, MeshRef(), {SDEngine::AssetRef{}, {.guid = TestGuid(99), .file_id = 1}, MaterialRef()});

    fixture.Run();

    const auto& out = fixture.Output();
    REQUIRE(out.meshes.size() == 1);
    REQUIRE(out.meshes[0].material_count == 3);
    const auto first = out.meshes[0].material_first;
    CHECK(out.materials[first].model == SDEngine::RenderPipeline::NO_MODEL);
    CHECK(out.materials[first + 1].model == SDEngine::RenderPipeline::NO_MODEL);
    CHECK(out.materials[first + 2].model == 0);
}

TEST_CASE("RenderExtract: the builtin particle material goes to the material cache")
{
    ExtractFixture fixture;
    const SDEngine::Guid builtin = SDEngine::Asset::BuiltinAssets::GetGuid().GetGuid();
    const SDEngine::AssetRef cube{.guid = builtin, .file_id = 10202};
    const SDEngine::AssetRef particle = SDEngine::Asset::BuiltinAssets::GetDefaultParticleMaterial();
    fixture.AddMesh(1, cube, {particle});

    fixture.Run();

    const auto& out = fixture.Output();
    REQUIRE(out.meshes.size() == 1);
    REQUIRE(out.meshes[0].material_count == 1);
    // 空の指定にすると、メッシュが持つ白の材質で描かれる。MaterialCache に引かせて、描かない。
    CHECK(out.materials[out.meshes[0].material_first].asset == particle);
    CHECK_FALSE(fixture.models->FindMaterial(particle).has_value());
    const auto mesh = fixture.models->FindMesh(cube);
    REQUIRE(mesh.has_value());
    CHECK(fixture.models->GetModel(mesh->model).materials.size() == 1);
}

TEST_CASE("RenderExtractSystem takes the first enabled Camera and the lights from the world matrix")
{
    ExtractFixture fixture;
    // 無効なカメラは飛ばし、次の有効なカメラを使う。
    auto disabled = *fixture.scene.CreateEntity(TestGuid(1));
    disabled.Add(SDEngine::Scene::Transform{});
    disabled.Add(SDEngine::Scene::Camera{.enabled = false});
    auto camera_entity = *fixture.scene.CreateEntity(TestGuid(2));
    // Y 軸まわりに 90 度回して、+Z を +X へ向ける（左手系）。
    const float half = 0.7853981633974483f;
    camera_entity.Add(SDEngine::Scene::Transform{.local_position = {1.0f, 2.0f, 3.0f},
                                                 .local_rotation = {0.0f, std::sin(half), 0.0f, std::cos(half)}});
    camera_entity.Add(SDEngine::Scene::Camera{
        .field_of_view = 90.0f, .near_clip_plane = 0.5f, .far_clip_plane = 50.0f, .volume_mask = {.bits = 6}});
    // Directional は、+Z を向く光。面から光源への向きは -Z。
    auto light_entity = *fixture.scene.CreateEntity(TestGuid(3));
    light_entity.Add(SDEngine::Scene::Transform{});
    light_entity.Add(SDEngine::Scene::Light{.color = {1.0f, 0.5f, 0.25f, 1.0f}, .intensity = 2.0f});
    auto off_light = *fixture.scene.CreateEntity(TestGuid(4));
    off_light.Add(SDEngine::Scene::Transform{});
    off_light.Add(SDEngine::Scene::Light{.enabled = false});

    fixture.Run();

    const auto& out = fixture.Output();
    REQUIRE(out.camera.has_value());
    const auto& camera = out.camera->camera;
    CHECK(camera.position.x == doctest::Approx(1.0f));
    CHECK(camera.position.y == doctest::Approx(2.0f));
    CHECK(camera.position.z == doctest::Approx(3.0f));
    CHECK(camera.fov_y == doctest::Approx(1.5707963f));
    CHECK(camera.near_plane == doctest::Approx(0.5f));
    CHECK(camera.far_plane == doctest::Approx(50.0f));
    CHECK(out.camera->volume_mask == 6u);
    // カメラの回転が、ワールド行列の回転と同じ（+Z が +X へ向く）。
    const SDEngine::Matrix4x4 rotation = SDEngine::MakeRotation(camera.rotation);
    CHECK(rotation.m[2][0] == doctest::Approx(1.0f));
    CHECK(rotation.m[2][2] == doctest::Approx(0.0f).epsilon(0.0001));

    REQUIRE(out.lights.size() == 1);
    const auto& light = out.lights[0];
    CHECK(light.type == SDEngine::RenderPipeline::RenderLightType::Directional);
    CHECK(light.to_light.z == doctest::Approx(-1.0f));
    CHECK(light.intensity == doctest::Approx(2.0f));
    CHECK(light.color.y == doctest::Approx(0.5f));
}

// カメラの Background Type と Background Color を RenderCamera に写す。既定は Skybox と、sRGB の
// (64, 128, 191)（リニアで持つ）。
TEST_CASE("RenderExtractSystem copies the camera background to the RenderCamera")
{
    const auto to_srgb8 = [](float linear) {
        return std::lround((1.055f * std::pow(linear, 1.0f / 2.4f) - 0.055f) * 255.0f);
    };
    {
        ExtractFixture fixture;
        auto entity = *fixture.scene.CreateEntity(TestGuid(1));
        entity.Add(SDEngine::Scene::Transform{});
        entity.Add(SDEngine::Scene::Camera{});
        fixture.Run();
        const auto& out = fixture.Output();
        REQUIRE(out.camera.has_value());
        CHECK_FALSE(out.camera->solid_background);
        CHECK(to_srgb8(out.camera->background_color.x) == 64);
        CHECK(to_srgb8(out.camera->background_color.y) == 128);
        CHECK(to_srgb8(out.camera->background_color.z) == 191);
    }
    {
        ExtractFixture fixture;
        auto entity = *fixture.scene.CreateEntity(TestGuid(1));
        entity.Add(SDEngine::Scene::Transform{});
        entity.Add(SDEngine::Scene::Camera{.background_type = SDEngine::Scene::CameraBackgroundType::SolidColor,
                                           .background_color = {0.25f, 0.5f, 0.75f, 1.0f}});
        fixture.Run();
        const auto& out = fixture.Output();
        REQUIRE(out.camera.has_value());
        CHECK(out.camera->solid_background);
        CHECK(out.camera->background_color.x == 0.25f);
        CHECK(out.camera->background_color.y == 0.5f);
        CHECK(out.camera->background_color.z == 0.75f);
    }
}

// 背景を塗る色。Skybox は、空（太陽か一様な環境）が無いときだけ塗る。Solid Color は、空があっても塗る。
// カメラが無ければ塗らない。
TEST_CASE("ResolveBackgroundColor fills when there is no sky or the camera is Solid Color")
{
    namespace RenderPipeline = SDEngine::RenderPipeline;
    RenderPipeline::RenderScene scene;
    CHECK_FALSE(RenderPipeline::ResolveBackgroundColor(scene).has_value());

    scene.camera =
        RenderPipeline::RenderCamera{.camera = RenderPipeline::Camera::LookAt({0, 0, -3}, {0, 0, 0}, {0, 1, 0}),
                                     .background_color = {0.25f, 0.5f, 0.75f}};
    const auto no_sky = RenderPipeline::ResolveBackgroundColor(scene);
    REQUIRE(no_sky.has_value());
    CHECK(no_sky->x == 0.25f);
    CHECK(no_sky->y == 0.5f);
    CHECK(no_sky->z == 0.75f);

    scene.sun = RenderPipeline::RenderSun{};
    CHECK_FALSE(RenderPipeline::ResolveBackgroundColor(scene).has_value());
    scene.camera->solid_background = true;
    CHECK(RenderPipeline::ResolveBackgroundColor(scene).has_value());

    scene.camera->solid_background = false;
    scene.sun.reset();
    scene.uniform_environment = SDEngine::Float3{1, 1, 1};
    CHECK_FALSE(RenderPipeline::ResolveBackgroundColor(scene).has_value());
}

// Volume パネルの Camera の候補。有効でアクティブなカメラをすべて、Tag が MainCamera のものを先頭に並べる。
TEST_CASE("RenderExtractSystem lists the cameras for the Volume panel with the MainCamera first")
{
    ExtractFixture fixture;
    auto first = *fixture.scene.CreateEntity(TestGuid(1));
    first.Add(SDEngine::Scene::Transform{.local_position = {1.0f, 0.0f, 0.0f}});
    first.Add(SDEngine::Scene::Camera{});
    auto main_camera = *fixture.scene.CreateEntity(TestGuid(2));
    main_camera.Add(SDEngine::Scene::Transform{.local_position = {2.0f, 0.0f, 0.0f}});
    main_camera.Add(SDEngine::Scene::EntityInfo{.name = "Main", .tag_string = "MainCamera"});
    main_camera.Add(SDEngine::Scene::Camera{.volume_mask = {.bits = 6u}});
    auto disabled = *fixture.scene.CreateEntity(TestGuid(3));
    disabled.Add(SDEngine::Scene::Transform{});
    disabled.Add(SDEngine::Scene::Camera{.enabled = false});

    fixture.Run();

    const auto& cameras = fixture.Output().cameras;
    REQUIRE(cameras.size() == 2);
    CHECK(cameras[0].entity == TestGuid(2));
    CHECK(cameras[0].volume_mask == 6u);
    CHECK(cameras[0].position.x == doctest::Approx(2.0f));
    CHECK(cameras[1].entity == TestGuid(1));
    // 描くカメラは、Tag が MainCamera のもの。
    REQUIRE(fixture.Output().camera.has_value());
    CHECK(fixture.Output().camera->camera.position.x == doctest::Approx(2.0f));
    CHECK(fixture.Output().camera->is_main);
    CHECK(fixture.Output().main_camera_name == "Main");
}

TEST_CASE("RenderExtractSystem draws the first valid camera when no MainCamera exists")
{
    ExtractFixture fixture;
    auto first = *fixture.scene.CreateEntity(TestGuid(1));
    first.Add(SDEngine::Scene::Transform{.local_position = {1.0f, 0.0f, 0.0f}});
    first.Add(SDEngine::Scene::Camera{});

    fixture.Run();

    REQUIRE(fixture.Output().camera.has_value());
    CHECK(fixture.Output().camera->camera.position.x == doctest::Approx(1.0f));
    CHECK_FALSE(fixture.Output().camera->is_main);
    CHECK(fixture.Output().main_camera_name.empty());
}

TEST_CASE("RenderExtractSystem passes the Volume inputs to the RenderScene")
{
    ExtractFixture fixture;
    auto entity = *fixture.scene.CreateEntity(TestGuid(1));
    entity.Add(SDEngine::Scene::Transform{});
    entity.Add(SDEngine::Scene::Volume{.priority = 3.0f});

    fixture.Run();

    REQUIRE(fixture.Output().volumes.size() == 1);
    CHECK(fixture.Output().volumes[0].priority == doctest::Approx(3.0f));
}

TEST_CASE("RenderExtractSystem without models draws no mesh but still extracts the camera")
{
    ExtractFixture fixture;
    SDEngine::GetRenderExtractContext().models = nullptr;
    fixture.AddMesh(1, MeshRef(), {});
    auto camera_entity = *fixture.scene.CreateEntity(TestGuid(2));
    camera_entity.Add(SDEngine::Scene::Transform{});
    camera_entity.Add(SDEngine::Scene::Camera{});

    fixture.Run();

    CHECK(fixture.Output().meshes.empty());
    CHECK(fixture.Output().camera.has_value());
}

TEST_CASE("RenderExtractSystem does not allocate in the steady state")
{
    ExtractFixture fixture;
    fixture.AddMesh(1, MeshRef(), {MaterialRef()});
    fixture.AddMesh(2, MeshRef(), {MaterialRef()});
    // 引けない参照があっても、2 回目からは確保しない（引けなかったことも覚える）。
    fixture.AddMesh(3, {.guid = TestGuid(99), .file_id = 1}, {});
    auto camera_entity = *fixture.scene.CreateEntity(TestGuid(4));
    camera_entity.Add(SDEngine::Scene::Transform{});
    camera_entity.Add(SDEngine::Scene::Camera{});
    auto light_entity = *fixture.scene.CreateEntity(TestGuid(5));
    light_entity.Add(SDEngine::Scene::Transform{});
    light_entity.Add(SDEngine::Scene::Light{});
    auto volume_entity = *fixture.scene.CreateEntity(TestGuid(6));
    volume_entity.Add(SDEngine::Scene::Transform{});
    volume_entity.Add(SDEngine::Scene::Volume{});

    fixture.Run();
    fixture.Run();

    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    for (int32_t frame = 0; frame < 10; ++frame)
    {
        SDEngine::Scene::SystemContext context{fixture.scene, {}};
        fixture.system.Update(context);
    }
    const uint64_t after = SDEngine::Tests::GetThreadAllocationCount();

    CHECK(after == before);
    CHECK(fixture.Output().meshes.size() == 2);
}

TEST_CASE("test_skinning_pose: pose and extract do not allocate in the steady state")
{
    // 同梱の VRM はデモのプロジェクトにあるので、リポジトリの根から Samples/Demo/Assets を走査する。
    const std::filesystem::path root = SDEngine::Tests::FindRepositoryRoot();
    SDEngine::Asset::AssetRegistry registry;
    registry.Scan(root, "Samples/Demo/Assets");
    SDEngine::ModelLibrary models(registry, root);
    auto& context = SDEngine::GetRenderExtractContext();
    context.models = &models;
    context.volume_profiles = nullptr;
    context.selection.clear();
    context.scene = {};

    SDEngine::Scene::Scene scene;
    const std::string text = SDEngine::Tests::ReadAllBytes(root / "Tests/Scenes/test_skinning_pose.scene");
    REQUIRE_FALSE(text.empty());
    const auto loaded = SDEngine::Scene::LoadSceneYaml(scene, text);
    REQUIRE(loaded.has_value());

    SDEngine::Scene::SkinningPoseSystem pose_system;
    SDEngine::RenderExtractSystem extract_system;
    const auto frame = [&] {
        SDEngine::Scene::UpdateTransforms(scene);
        SDEngine::Scene::SystemContext system_context{scene, {}};
        pose_system.Update(system_context);
        extract_system.Update(system_context);
    };
    // 初回は VRM の読み込みとスキンの結び直しで確保する。
    frame();
    frame();
    frame();
    REQUIRE_FALSE(context.scene.meshes.empty());
    CHECK(context.scene.meshes.front().bone_count > 1);
    CHECK_FALSE(context.scene.bone_matrices.empty());

    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    for (int32_t index = 0; index < 10; ++index)
    {
        frame();
    }
    const uint64_t after = SDEngine::Tests::GetThreadAllocationCount();
    // 変換の更新（UpdateTransforms）も含めて、定常状態では確保しない。
    CHECK(after == before);

    context.models = nullptr;
    context.scene = {};
}

TEST_CASE("RenderScene::Clear empties the lists and keeps the capacity")
{
    SDEngine::RenderPipeline::RenderScene scene;
    scene.meshes.resize(10);
    scene.materials.resize(10);
    scene.lights.resize(2);
    scene.volumes.resize(3);
    scene.audio_ranges.resize(4);
    scene.audio_icons.resize(5);
    scene.particle_shapes.resize(2);
    scene.camera = SDEngine::RenderPipeline::RenderCamera{};
    scene.ambient = {0.5f, 0.5f, 0.5f};
    const size_t capacity = scene.meshes.capacity();

    scene.Clear();

    CHECK(scene.meshes.empty());
    CHECK(scene.materials.empty());
    CHECK(scene.lights.empty());
    CHECK(scene.volumes.empty());
    CHECK(scene.audio_ranges.empty());
    CHECK(scene.audio_icons.empty());
    CHECK(scene.particle_shapes.empty());
    CHECK_FALSE(scene.camera.has_value());
    CHECK(scene.meshes.capacity() == capacity);
    CHECK(scene.ambient.x == doctest::Approx(0.5f));
}

TEST_CASE("ModelLibrary finds the mesh and the material by fileID in the .meta")
{
    ExtractFixture fixture;
    const auto mesh = fixture.models->FindMesh(MeshRef());
    REQUIRE(mesh.has_value());
    CHECK(mesh->model == 0);
    CHECK(mesh->mesh == 0);
    const auto material = fixture.models->FindMaterial(MaterialRef());
    REQUIRE(material.has_value());
    CHECK(material->material == 0);
    // 種類が違う参照（メッシュの fileID をマテリアルとして引く）は引けない。
    CHECK_FALSE(fixture.models->FindMaterial(MeshRef()).has_value());
    CHECK_FALSE(fixture.models->FindMesh(MaterialRef()).has_value());
    CHECK_FALSE(fixture.models->FindMesh({}).has_value());
    CHECK(fixture.models->GetModelCount() == 1);
    CHECK_FALSE(fixture.models->IsUploaded(0));
}

TEST_CASE("ModelLibrary does not draw a model whose .meta is missing")
{
    SDEngine::Tests::TemporaryDirectory directory;
    WriteFile(directory.GetPath() / "Assets" / "tri.gltf", MakeGltf());
    SDEngine::Asset::AssetRegistry registry;
    registry.Scan(directory.GetPath());
    SDEngine::ModelLibrary models(registry, directory.GetPath());

    CHECK_FALSE(models.FindMesh(MeshRef()).has_value());
    CHECK(models.GetModelCount() == 0);
}

// 内蔵アセットは、ファイルも .meta も GUID の表も使わずに、固定の GUID と fileID で引ける。
TEST_CASE("ModelLibrary resolves the builtin meshes and the default material without a GUID table")
{
    SDEngine::Asset::AssetRegistry registry;
    SDEngine::ModelLibrary models(registry, std::filesystem::path());
    const SDEngine::Guid guid = SDEngine::Asset::BuiltinAssets::GetGuid().GetGuid();

    for (const auto& asset : SDEngine::Asset::BuiltinAssets::GetAssets())
    {
        const SDEngine::AssetRef reference{.guid = guid, .file_id = asset.file_id};
        if (asset.kind == SDEngine::Asset::BuiltinAssetKind::Mesh)
        {
            const auto mesh = models.FindMesh(reference);
            REQUIRE(mesh.has_value());
            CHECK(models.GetModel(mesh->model).meshes[mesh->mesh].name == asset.name);
        }
        else if (asset.kind == SDEngine::Asset::BuiltinAssetKind::Material)
        {
            const auto material = models.FindMaterial(reference);
            REQUIRE(material.has_value());
            CHECK(models.GetModel(material->model).materials[material->material].name == asset.name);
        }
    }
    // 3 つのメッシュと 1 つのマテリアルは、同じモデル（1 つ）に入る。
    CHECK(models.GetModelCount() == 1);

    // 内蔵の GUID で、表に無い fileID は引けない。
    CHECK_FALSE(models.FindMesh({.guid = guid, .file_id = 1}).has_value());
}

TEST_CASE("ui world pointer: ray matches the drawn camera")
{
    // 拡大 (2, 1, 1) では回転の行が直交せず、描画の行列の逆とレイが少しずれる。
    struct Case
    {
        SDEngine::Vector3 parent_scale;
        SDEngine::Float3 position;
        float pixel_tolerance;
    };
    const Case cases[] = {{{2.0f, 1.0f, 1.0f}, {12.0f, 2.0f, 3.0f}, 4.0f},
                          {{2.0f, 2.0f, 2.0f}, {12.0f, 4.0f, 6.0f}, 0.05f}};
    for (const Case& test : cases)
    {
        CAPTURE(test.parent_scale.y);
        ExtractFixture fixture;
        fixture.scene.SetUiScreenSize({1600, 800});
        const auto make_camera = [&fixture](uint32_t id, const SDEngine::Scene::Transform& transform, const char* tag) {
            auto entity = *fixture.scene.CreateEntity(TestGuid(id));
            entity.Add(SDEngine::Scene::EntityInfo{.tag_string = tag});
            entity.Add(transform);
            entity.Add(
                SDEngine::Scene::Camera{.field_of_view = 60.0f, .near_clip_plane = 0.5f, .far_clip_plane = 50.0f});
            return entity;
        };
        make_camera(1, {.local_position = {9.0f, 9.0f, 9.0f}}, "Untagged");
        auto parent = *fixture.scene.CreateEntity(TestGuid(2));
        parent.Add(SDEngine::Scene::EntityInfo{});
        parent.Add(SDEngine::Scene::Transform{.local_position = {10.0f, 0.0f, 0.0f}, .local_scale = test.parent_scale});
        const float half = 3.14159265f / 12.0f;
        auto main_camera = make_camera(
            3, {.local_position = {1.0f, 2.0f, 3.0f}, .local_rotation = {0.0f, std::sin(half), 0.0f, std::cos(half)}},
            "MainCamera");
        REQUIRE(fixture.scene.SetParent(main_camera, parent, 0).has_value());
        make_camera(4, {.local_position = {-5.0f, 0.0f, 0.0f}}, "MainCamera");

        fixture.Run();

        REQUIRE(fixture.Output().camera.has_value());
        CHECK(fixture.Output().camera->is_main);
        const auto& camera = fixture.Output().camera->camera;
        const SDEngine::Matrix4x4 matrix = camera.GetViewProjectionMatrix(2.0f);
        for (const SDEngine::Vector2 point :
             {SDEngine::Vector2{800.0f, 400.0f}, SDEngine::Vector2{1600.0f, 0.0f}, SDEngine::Vector2{200.0f, 700.0f}})
        {
            CAPTURE(point.x);
            const auto ray = SDEngine::Scene::ScreenToRay(fixture.scene, point);
            REQUIRE(ray.has_value());
            CHECK(std::abs(camera.position.x - test.position.x) <= 0.0001f);
            CHECK(std::abs(ray->origin.x - test.position.x) <= 0.0001f);
            CHECK(std::abs(ray->origin.y - test.position.y) <= 0.0001f);
            CHECK(std::abs(ray->origin.z - test.position.z) <= 0.0001f);
            CHECK(ray->near_depth == camera.near_plane);
            CHECK(ray->far_depth == camera.far_plane);
            const std::array<float, 4> world = {ray->origin.x + ray->direction.x * 5.0f,
                                                ray->origin.y + ray->direction.y * 5.0f,
                                                ray->origin.z + ray->direction.z * 5.0f, 1.0f};
            std::array<float, 4> clip{};
            for (int32_t row = 0; row < 4; ++row)
            {
                for (int32_t column = 0; column < 4; ++column)
                {
                    clip[column] += world[row] * matrix.m[row][column];
                }
            }
            CHECK(std::abs((clip[0] / clip[3] + 1.0f) * 800.0f - point.x) <= test.pixel_tolerance);
            CHECK(std::abs((1.0f - clip[1] / clip[3]) * 400.0f - point.y) <= test.pixel_tolerance);
        }
    }
}
