#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/AssetRegistry.h"
#include "Asset/BuiltinAssets.h"
#include "Common/GpuTestContext.h"
#include "Common/TestData.h"
#include "Common/TestFiles.h"
#include "Common/Tolerances.h"
#include "Core/ImageCompare.h"
#include "Core/Math.h"
#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/RaytracingSupport.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderHardwareInterface/Samplers.h"
#include "RenderPipeline/Camera.h"
#include "RenderPipeline/MaterialCache.h"
#include "RenderPipeline/ModelUploader.h"
#include "RenderPipeline/PathTracer/PathTracer.h"
#include "RenderPipeline/RaytracingScene.h"
#include "RenderPipeline/RenderScene.h"
#include "RenderPipeline/TextureUploader.h"

// パストレーサと Surface Cache GI のテストが共有する GPU の部品と Cornell Box（PathTracerTests.cpp から移した）。
namespace PathTracerTestSupport
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;
    namespace Rhi = SDEngine::RenderHardwareInterface;

    constexpr float PI = 3.14159265358979f;
    // 組み込みモデルのメッシュの番号（Asset::BuiltinAssets の並び）。
    constexpr uint32_t CUBE_MESH = 0;
    constexpr uint32_t SPHERE_MESH = 1;
    constexpr uint32_t PLANE_MESH = 2;
    constexpr int64_t MATERIAL_FILE_ID = 2100000;

    struct FrameGuard
    {
        Rhi::FrameResources* frames = nullptr;
        ~FrameGuard()
        {
            if (frames != nullptr)
            {
                (void)frames->WaitIdle();
            }
        }
    };

    // テストが共有する GPU の部品。組み込みモデルは作るときに送る。
    struct Harness
    {
        explicit Harness(Tests::GpuTestContext& context) : gpu(context)
        {
            Rhi::CreateDefaultSamplers(this->gpu.GetDevice(), this->gpu.GetHeap());
            auto created = Rhi::FrameResources::Create(this->gpu.GetDevice());
            REQUIRE(created.has_value());
            this->frames = std::move(*created);
            this->guard.frames = this->frames.get();
            this->textures =
                std::make_unique<TextureUploader>(this->gpu.GetDevice(), this->gpu.GetHeap(), *this->frames);
            this->uploader = std::make_unique<ModelUploader>(this->gpu.GetDevice(), this->gpu.GetHeap(), *this->frames,
                                                             *this->textures);
            const std::filesystem::path data = Tests::FindRepositoryRoot();
            this->registry.Scan(data, "Samples/Demo/Assets/VisualTests/Data/Material");
            auto cache = MaterialCache::Create(*this->textures, this->registry, data);
            REQUIRE(cache.has_value());
            this->materials = std::move(*cache);

            REQUIRE(this->frames->BeginFrame().has_value());
            auto uploaded = this->uploader->Upload(Asset::BuiltinAssets::CreateModelData());
            REQUIRE(uploaded.has_value());
            this->models.push_back(std::move(*uploaded));
            REQUIRE(this->frames->EndFrame().has_value());
            REQUIRE(this->frames->WaitIdle().has_value());
        }

        Tests::GpuTestContext& gpu;
        std::unique_ptr<Rhi::FrameResources> frames;
        FrameGuard guard;
        std::unique_ptr<TextureUploader> textures;
        std::unique_ptr<ModelUploader> uploader;
        Asset::AssetRegistry registry;
        std::unique_ptr<MaterialCache> materials;
        std::vector<GpuModel> models;
    };

    inline Float4 AxisAngle(const Float3& axis, float degrees)
    {
        const float half = degrees * PI / 360.0f;
        const float s = std::sin(half);
        return {axis.x * s, axis.y * s, axis.z * s, std::cos(half)};
    }

    inline void AddMesh(RenderScene& scene, uint32_t mesh, const Matrix4x4& world, const std::string& guid)
    {
        RenderMeshItem item;
        item.world = world;
        item.previous_world = world;
        item.model = 0;
        item.mesh = mesh;
        if (!guid.empty())
        {
            const auto parsed = Guid::Parse(guid);
            REQUIRE(parsed.has_value());
            item.material_first = static_cast<uint32_t>(scene.materials.size());
            item.material_count = 1;
            scene.materials.push_back({.asset = {.guid = *parsed, .file_id = MATERIAL_FILE_ID}});
        }
        scene.meshes.push_back(item);
    }

    inline Matrix4x4 MakeWorld(const Float3& scale, const Float4& rotation, const Float3& position)
    {
        return Multiply(Multiply(MakeScaling(scale), MakeRotation(rotation)), MakeTranslation(position));
    }

    // Cornell Box（Tests/Scenes/test_cornell_box.scene と同じ配置）。x は -2.75 から 2.75、y と z は 0 から 5.5。
    // 左の壁が赤、右の壁が緑。天井の下に Spot ライトを 1 つ置く。
    inline RenderScene MakeCornellBox()
    {
        const std::string white = "6a00000000000000000000000000c0b1";
        const std::string red = "6a00000000000000000000000000c0b2";
        const std::string green = "6a00000000000000000000000000c0b3";
        const Float4 identity = {0, 0, 0, 1};
        // Plane は 10 m 四方で、表は +y。ラスタライズは裏面を捨てるので、どの面も表を箱の内側へ向ける
        // （.scene の回転と同じ。パストレーサは両面なので向きに依らない）。
        const Float3 wall = {0.55f, 0.55f, 0.55f};
        RenderScene scene;
        AddMesh(scene, PLANE_MESH, MakeWorld(wall, identity, {0, 0, 2.75f}), white);
        AddMesh(scene, PLANE_MESH, MakeWorld(wall, AxisAngle({0, 0, 1}, 180), {0, 5.5f, 2.75f}), white);
        AddMesh(scene, PLANE_MESH, MakeWorld(wall, AxisAngle({1, 0, 0}, -90), {0, 2.75f, 5.5f}), white);
        AddMesh(scene, PLANE_MESH, MakeWorld(wall, AxisAngle({0, 0, 1}, -90), {-2.75f, 2.75f, 2.75f}), red);
        AddMesh(scene, PLANE_MESH, MakeWorld(wall, AxisAngle({0, 0, 1}, 90), {2.75f, 2.75f, 2.75f}), green);
        AddMesh(scene, CUBE_MESH, MakeWorld({1.65f, 3.3f, 1.65f}, AxisAngle({0, 1, 0}, 17), {-0.9f, 1.65f, 3.5f}),
                white);
        AddMesh(scene, CUBE_MESH, MakeWorld({1.65f, 1.65f, 1.65f}, AxisAngle({0, 1, 0}, -17), {0.9f, 0.825f, 1.7f}),
                white);
        scene.lights.push_back({.type = RenderLightType::Spot,
                                .position = {0, 5.4f, 2.75f},
                                .to_light = {0, 1, 0},
                                .color = {1, 1, 1},
                                .intensity = 2000.0f,
                                .range = 20.0f,
                                .spot_angle = 120.0f});
        scene.camera = RenderCamera{.camera = Camera::LookAt({0, 2.75f, -5.0f}, {0, 2.75f, 2.75f}, {0, 1, 0})};
        return scene;
    }
}
