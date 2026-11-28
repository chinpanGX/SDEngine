#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <windows.h>

#include <doctest/doctest.h>

#include "Asset/AssetRegistry.h"
#include "Asset/GltfImporter.h"
#include "Asset/MetaFile.h"
#include "Common/TestData.h"
#include "Common/TestFiles.h"
#include "Core/Math.h"
#include "Runtime/ModelLibrary.h"
#include "Runtime/RenderExtractSystem.h"
#include "Scene/Camera.h"
#include "Scene/EntityInfo.h"
#include "Scene/Light.h"
#include "Scene/MeshFilter.h"
#include "Scene/MeshRenderer.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"
#include "Scene/SceneWriter.h"
#include "Scene/Transform.h"
#include "Scene/TransformSystem.h"

namespace
{
    namespace Scn = SDEngine::Scene;

    // Sponza のシーンの光の向きと色、カメラの位置と向きは、FR-RHI-06 で基準の画像を作ったときのシーンの定義
    // （TestScenes.cpp の RenderSponza が持っていた値）と同じにする。
    constexpr SDEngine::Float3 CAMERA_EYE = {-11.0f, 2.0f, 0.5f};
    constexpr SDEngine::Float3 CAMERA_TARGET = {10.0f, 2.8f, 0.0f};
    constexpr SDEngine::Float3 LIGHT_TO_LIGHT = {0.3f, 0.9f, 0.3f};

    SDEngine::Guid EntityGuid(uint32_t n)
    {
        std::array<uint8_t, SDEngine::Guid::BYTE_COUNT> bytes{};
        bytes[0] = 0xA5;
        bytes[12] = static_cast<uint8_t>(n >> 24);
        bytes[13] = static_cast<uint8_t>(n >> 16);
        bytes[14] = static_cast<uint8_t>(n >> 8);
        bytes[15] = static_cast<uint8_t>(n);
        return SDEngine::Guid(bytes);
    }

    SDEngine::Quaternion ToQuaternion(const SDEngine::Float4& value)
    {
        return {value.x, value.y, value.z, value.w};
    }

    std::filesystem::path SceneFilePath()
    {
        return SDEngine::Tests::FindRepositoryRoot() / "Tests" / "Scenes" / "test_sponza.scene";
    }

    // Sponza.gltf のノード構成から、テスト用のシーンを組み立てる（D-TST-09）。ノードごとに GameObject と Transform、
    // メッシュを指すノードには Mesh Filter と Mesh Renderer を作る。メッシュとマテリアルの参照は、エディタが作った
    // .meta（Tests/Data/Sponza/glTF/Sponza.gltf.meta）の GUID と fileID。カメラと Directional の光を足す。
    void BuildTestSponzaScene(Scn::Scene& scene)
    {
        const std::string gltf_path = SDEngine::Tests::TestDataPath("Sponza/glTF/Sponza.gltf");
        const auto model = SDEngine::Asset::ImportGltf(gltf_path);
        REQUIRE(model.has_value());
        const auto meta = SDEngine::Asset::ReadMetaFile(SDEngine::Tests::ReadAllBytes(
            std::filesystem::path(std::u8string(gltf_path.begin(), gltf_path.end())) += ".meta"));
        REQUIRE(meta.has_value());
        std::vector<int64_t> mesh_ids;
        std::vector<int64_t> material_ids;
        for (const auto& sub_asset : meta->sub_assets)
        {
            (sub_asset.type == "Mesh" ? mesh_ids : material_ids).push_back(sub_asset.file_id);
        }
        REQUIRE(mesh_ids.size() == model->meshes.size());
        REQUIRE(material_ids.size() == model->materials.size());

        std::vector<Scn::Entity> entities;
        for (size_t index = 0; index < model->nodes.size(); ++index)
        {
            const SDEngine::Asset::NodeData& node = model->nodes[index];
            auto entity = *scene.CreateEntity(EntityGuid(static_cast<uint32_t>(index) + 1));
            entity.Add(Scn::EntityInfo{.name = node.name.empty() ? "Sponza" : node.name});
            entity.Add(Scn::Transform{.local_position = {node.translation.x, node.translation.y, node.translation.z},
                                      .local_rotation = ToQuaternion(node.rotation),
                                      .local_scale = {node.scale.x, node.scale.y, node.scale.z}});
            if (node.mesh >= 0)
            {
                const SDEngine::AssetRef model_ref{.guid = meta->guid.GetGuid(), .file_id = mesh_ids[node.mesh]};
                entity.Add(Scn::MeshFilter{.mesh = model_ref});
                Scn::MeshRenderer renderer;
                for (const auto& primitive : model->meshes[node.mesh].primitives)
                {
                    renderer.materials.push_back(primitive.material == SDEngine::Asset::NO_MATERIAL
                                                     ? SDEngine::AssetRef{}
                                                     : SDEngine::AssetRef{.guid = meta->guid.GetGuid(),
                                                                          .file_id = material_ids[primitive.material]});
                }
                entity.Add(std::move(renderer));
            }
            entities.push_back(entity);
        }
        // 親子（親はノードの番号が小さいとは限らないので、全部作ってからつなぐ）。
        for (size_t index = 0; index < model->nodes.size(); ++index)
        {
            if (model->nodes[index].parent >= 0)
            {
                REQUIRE(scene
                            .SetParent(entities[index], entities[static_cast<size_t>(model->nodes[index].parent)],
                                       UINT32_MAX)
                            .has_value());
            }
        }

        const uint32_t next = static_cast<uint32_t>(model->nodes.size()) + 1;
        auto camera = *scene.CreateEntity(EntityGuid(next));
        camera.Add(Scn::EntityInfo{.name = "Main Camera"});
        const SDEngine::Float4 look = SDEngine::MakeLookRotation(
            {CAMERA_TARGET.x - CAMERA_EYE.x, CAMERA_TARGET.y - CAMERA_EYE.y, CAMERA_TARGET.z - CAMERA_EYE.z},
            {0, 1, 0});
        camera.Add(Scn::Transform{.local_position = {CAMERA_EYE.x, CAMERA_EYE.y, CAMERA_EYE.z},
                                  .local_rotation = ToQuaternion(look)});
        camera.Add(Scn::Camera{.field_of_view = 60.0f,
                               .near_clip_plane = 0.1f,
                               .far_clip_plane = 100.0f,
                               .antialiasing = Scn::CameraAntialiasing::None});

        auto light = *scene.CreateEntity(EntityGuid(next + 1));
        light.Add(Scn::EntityInfo{.name = "Directional Light"});
        const float length = std::sqrt(LIGHT_TO_LIGHT.x * LIGHT_TO_LIGHT.x + LIGHT_TO_LIGHT.y * LIGHT_TO_LIGHT.y +
                                       LIGHT_TO_LIGHT.z * LIGHT_TO_LIGHT.z);
        // 光は +Z の向きへ照らす。面から光源への向きの逆に向ける。
        const SDEngine::Float4 light_rotation = SDEngine::MakeLookRotation(
            {-LIGHT_TO_LIGHT.x / length, -LIGHT_TO_LIGHT.y / length, -LIGHT_TO_LIGHT.z / length}, {0, 1, 0});
        light.Add(Scn::Transform{.local_rotation = ToQuaternion(light_rotation)});
        // 強さは lux（物理単位。D-TST-19）。既定の物理カメラ（EV100 約 14.6）で、前の基準画像に近い明るさになる。
        light.Add(Scn::Light{.color = {1.0f, 0.95f, 0.85f, 1.0f}, .intensity = 30000.0f});
    }
}

// Sponza が要るテストは、テストスイート RequiresSponza に入れる（RunTests.bat が Sponza の有無を見て別に実行する）。
TEST_SUITE("RequiresSponza")
{
    // ノード構成から作ったシーンと、置いてあるシーンのファイル（Tests/Scenes/test_sponza.scene）が同じ。
    // 作り直すときは、環境変数 SD_WRITE_TEST_SPONZA_SCENE を 1 にして実行する（Sponza の glTF か .meta を
    // 意図して変えたときだけ。ファイルが変わった差分は、レビューで見る）。
    TEST_CASE("Tests/Scenes/test_sponza.scene follows the node structure of Sponza.gltf")
    {
        Scn::Scene scene;
        BuildTestSponzaScene(scene);
        const auto written = Scn::WriteSceneYaml(scene);
        REQUIRE(written.has_value());

        const std::filesystem::path path = SceneFilePath();
        std::array<char, 8> flag{};
        const DWORD flag_length = GetEnvironmentVariableA("SD_WRITE_TEST_SPONZA_SCENE", flag.data(), 8);
        if (flag_length == 1 && flag[0] == '1')
        {
            std::ofstream stream(path, std::ios::binary);
            stream << *written;
        }
        CHECK(SDEngine::Tests::ReadAllBytes(path) == *written);
    }

    TEST_CASE("test_sponza.scene is extracted into the same draws as the nodes of Sponza.gltf") // FR-ECS-04
    {
        const std::filesystem::path data_root = std::filesystem::path(SDENGINE_TESTS_DIR) / "Data";
        SDEngine::Asset::AssetRegistry registry;
        registry.Scan(data_root, "Sponza");
        SDEngine::ModelLibrary models(registry, data_root);
        auto& extract = SDEngine::GetRenderExtractContext();
        extract.models = &models;

        Scn::Scene scene;
        const auto loaded = Scn::LoadSceneYaml(scene, SDEngine::Tests::ReadAllBytes(SceneFilePath()));
        REQUIRE(loaded.has_value());
        Scn::UpdateTransforms(scene);
        SDEngine::RenderExtractSystem system;
        Scn::SystemContext context{scene, {}};
        system.Update(context);

        const auto model = SDEngine::Asset::ImportGltf(SDEngine::Tests::TestDataPath("Sponza/glTF/Sponza.gltf"));
        REQUIRE(model.has_value());
        const std::vector<SDEngine::Matrix4x4> worlds = model->ComputeWorldMatrices();
        const auto& out = extract.scene;
        std::vector<uint32_t> nodes_with_mesh;
        for (size_t index = 0; index < model->nodes.size(); ++index)
        {
            if (model->nodes[index].mesh >= 0)
            {
                nodes_with_mesh.push_back(static_cast<uint32_t>(index));
            }
        }
        REQUIRE(out.meshes.size() == nodes_with_mesh.size());
        for (size_t item_index = 0; item_index < out.meshes.size(); ++item_index)
        {
            const auto& item = out.meshes[item_index];
            const uint32_t node_index = nodes_with_mesh[item_index];
            CHECK(item.mesh == static_cast<uint32_t>(model->nodes[node_index].mesh));
            for (int32_t row = 0; row < 4; ++row)
            {
                for (int32_t column = 0; column < 4; ++column)
                {
                    CHECK(item.world.m[row][column] ==
                          doctest::Approx(worlds[node_index].m[row][column]).epsilon(1e-5));
                }
            }
            // プリミティブごとのマテリアルが、glTF のプリミティブが指すマテリアルと同じ。
            const auto& primitives = model->meshes[item.mesh].primitives;
            REQUIRE(item.material_count == primitives.size());
            for (size_t primitive_index = 0; primitive_index < primitives.size(); ++primitive_index)
            {
                const auto& reference = out.materials[item.material_first + primitive_index];
                if (primitives[primitive_index].material == SDEngine::Asset::NO_MATERIAL)
                {
                    CHECK(reference.model == SDEngine::RenderPipeline::NO_MODEL);
                }
                else
                {
                    CHECK(reference.model == item.model);
                    CHECK(reference.material == primitives[primitive_index].material);
                }
            }
        }

        REQUIRE(out.camera.has_value());
        CHECK(out.camera->camera.position.x == doctest::Approx(CAMERA_EYE.x));
        CHECK(out.camera->camera.position.y == doctest::Approx(CAMERA_EYE.y));
        CHECK(out.camera->camera.position.z == doctest::Approx(CAMERA_EYE.z));
        CHECK(out.camera->camera.fov_y == doctest::Approx(1.0471976f));
        const SDEngine::Float4 expected_rotation = SDEngine::MakeLookRotation(
            {CAMERA_TARGET.x - CAMERA_EYE.x, CAMERA_TARGET.y - CAMERA_EYE.y, CAMERA_TARGET.z - CAMERA_EYE.z},
            {0, 1, 0});
        // クォータニオンは q と -q が同じ回転。
        const auto& rotation = out.camera->camera.rotation;
        const float dot = rotation.x * expected_rotation.x + rotation.y * expected_rotation.y +
                          rotation.z * expected_rotation.z + rotation.w * expected_rotation.w;
        CHECK(std::abs(dot) == doctest::Approx(1.0f).epsilon(1e-5));

        REQUIRE(out.lights.size() == 1);
        const float length = std::sqrt(LIGHT_TO_LIGHT.x * LIGHT_TO_LIGHT.x + LIGHT_TO_LIGHT.y * LIGHT_TO_LIGHT.y +
                                       LIGHT_TO_LIGHT.z * LIGHT_TO_LIGHT.z);
        CHECK(out.lights[0].to_light.x == doctest::Approx(LIGHT_TO_LIGHT.x / length).epsilon(1e-5));
        CHECK(out.lights[0].to_light.y == doctest::Approx(LIGHT_TO_LIGHT.y / length).epsilon(1e-5));
        CHECK(out.lights[0].to_light.z == doctest::Approx(LIGHT_TO_LIGHT.z / length).epsilon(1e-5));

        extract.models = nullptr;
        extract.scene = {};
    }
}
