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

// リファレンスのパストレーサ（FR-GI-02）。
namespace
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
            const std::filesystem::path data = std::filesystem::path(Tests::TestDataPath("Material")).parent_path();
            this->registry.Scan(data, "Material");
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

    // 目標の spp まで蓄積して、RGBA（RGB が平均、A が spp）を返す。
    std::vector<float> RenderPathTraced(Harness& harness, const RenderScene& scene, const PathTracerSettings& settings,
                                        uint32_t width, uint32_t height)
    {
        Rhi::Device& device = harness.gpu.GetDevice();
        auto tracer =
            PathTracer::Create(device, harness.gpu.GetHeap(), harness.gpu.GetRootSignature(), harness.gpu.GetCompiler(),
                               harness.gpu.GetShaderPath("PathTracer/PathTracer.hlsl"), width, height, 64, 16);
        if (!tracer)
        {
            FAIL("PathTracer.hlsl のコンパイルかパイプラインの作成に失敗した");
        }
        auto raytracing = RaytracingScene::Create(device, harness.gpu.GetHeap(), 1, 64);
        REQUIRE(raytracing.has_value());
        const uint64_t bytes = static_cast<uint64_t>(width) * height * 4 * sizeof(float);
        auto readback = Rhi::ReadbackBuffer::CreateForBuffer(device, bytes);
        REQUIRE(readback.has_value());

        const PathTracerEnvironment environment = MakePathTracerEnvironment(scene);
        bool first = true;
        while (!(*tracer)->IsConverged())
        {
            REQUIRE(harness.frames->BeginFrame().has_value());
            Rhi::CommandList& commands = harness.frames->GetCommandList();
            if (first)
            {
                REQUIRE((*raytracing)->Update(commands, scene, harness.models, harness.materials.get(), 0).has_value());
                first = false;
            }
            REQUIRE((*tracer)
                        ->Render(commands, scene, environment, **raytracing, 0, harness.models, *harness.materials,
                                 settings)
                        .has_value());
            if ((*tracer)->IsConverged())
            {
                commands.CopyBufferToReadback((*tracer)->GetAccumulation(), **readback);
            }
            REQUIRE(harness.frames->EndFrame().has_value());
        }
        REQUIRE(harness.frames->WaitIdle().has_value());
        const auto data = (*readback)->Read();
        REQUIRE(data.has_value());
        REQUIRE(data->size() >= bytes);
        std::vector<float> pixels(static_cast<size_t>(width) * height * 4);
        std::memcpy(pixels.data(), data->data(), bytes);
        return pixels;
    }

    float Luminance(const float* rgba)
    {
        return 0.2126f * rgba[0] + 0.7152f * rgba[1] + 0.0722f * rgba[2];
    }

    Float4 AxisAngle(const Float3& axis, float degrees)
    {
        const float half = degrees * PI / 360.0f;
        const float s = std::sin(half);
        return {axis.x * s, axis.y * s, axis.z * s, std::cos(half)};
    }

    void AddMesh(RenderScene& scene, uint32_t mesh, const Matrix4x4& world, const std::string& guid)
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

    Matrix4x4 MakeWorld(const Float3& scale, const Float4& rotation, const Float3& position)
    {
        return Multiply(Multiply(MakeScaling(scale), MakeRotation(rotation)), MakeTranslation(position));
    }

    // Cornell Box（Tests/Scenes/test_cornell_box.scene と同じ配置）。x は -2.75 から 2.75、y と z は 0 から 5.5。
    // 左の壁が赤、右の壁が緑。天井の下に Spot ライトを 1 つ置く。
    RenderScene MakeCornellBox()
    {
        const std::string white = "6a00000000000000000000000000c0b1";
        const std::string red = "6a00000000000000000000000000c0b2";
        const std::string green = "6a00000000000000000000000000c0b3";
        const Float4 identity = {0, 0, 0, 1};
        // Plane は 10 m 四方。
        const Float3 wall = {0.55f, 0.55f, 0.55f};
        RenderScene scene;
        AddMesh(scene, PLANE_MESH, MakeWorld(wall, identity, {0, 0, 2.75f}), white);
        AddMesh(scene, PLANE_MESH, MakeWorld(wall, identity, {0, 5.5f, 2.75f}), white);
        AddMesh(scene, PLANE_MESH, MakeWorld(wall, AxisAngle({1, 0, 0}, 90), {0, 2.75f, 5.5f}), white);
        AddMesh(scene, PLANE_MESH, MakeWorld(wall, AxisAngle({0, 0, 1}, 90), {-2.75f, 2.75f, 2.75f}), red);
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

TEST_CASE("path tracer furnace: every sphere is within 2% of the background")
{
    constexpr uint32_t WIDTH = 256;
    constexpr uint32_t HEIGHT = 128;
    constexpr float SPHERE_SCALE = 1.6f;
    constexpr float CAMERA_DISTANCE = 8.0f;
    constexpr std::array<float, 3> COLUMN_X = {-2.4f, 0.0f, 2.4f};
    constexpr std::array<float, 2> ROW_Y = {1.0f, -1.0f};

    Tests::GpuTestContext gpu({.enable_gpu_based_validation = true});
    if (!Rhi::SupportsRayQuery(gpu.GetDevice()))
    {
        MESSAGE("DXR Tier 1.1 が無いので SKIP した");
        return;
    }
    Harness harness(gpu);

    // FurnaceTests と同じシーン（白い球 6 個、L = 1 の一様な環境）。
    RenderScene scene;
    scene.uniform_environment = Float3{1, 1, 1};
    scene.camera = RenderCamera{.camera = Camera::LookAt({0, 0, -CAMERA_DISTANCE}, {0, 0, 0}, {0, 1, 0})};
    for (size_t index = 0; index < 6; ++index)
    {
        AddMesh(scene, SPHERE_MESH,
                Multiply(MakeScaling({SPHERE_SCALE, SPHERE_SCALE, SPHERE_SCALE}),
                         MakeTranslation({COLUMN_X[index % 3], ROW_Y[index / 3], 0.0f})),
                std::format("6a0000000000000000000000000000e{}", index + 1));
    }

    PathTracerSettings settings;
    settings.mode = PathTracerMode::All;
    settings.spp = 1024;
    settings.seed = 1;
    settings.max_bounces = PathTracerSettings::kUnlimited;
    const std::vector<float> pixels = RenderPathTraced(harness, scene, settings, WIDTH, HEIGHT);

    const float tan_half = std::tan(scene.camera->camera.fov_y * 0.5f);
    const float aspect = static_cast<float>(WIDTH) / static_cast<float>(HEIGHT);
    const float radius = 0.5f * SPHERE_SCALE;
    const float radius_px = radius / std::sqrt(CAMERA_DISTANCE * CAMERA_DISTANCE - radius * radius) / tan_half *
                            static_cast<float>(HEIGHT) * 0.5f;
    std::array<double, 6> sums = {};
    std::array<uint32_t, 6> counts = {};
    double background_sum = 0.0;
    uint32_t background_count = 0;
    for (uint32_t y = 0; y < HEIGHT; ++y)
    {
        for (uint32_t x = 0; x < WIDTH; ++x)
        {
            const float value = Luminance(&pixels[(static_cast<size_t>(y) * WIDTH + x) * 4]);
            bool outside = true;
            for (size_t index = 0; index < 6; ++index)
            {
                const float ndc_x = COLUMN_X[index % 3] / (CAMERA_DISTANCE * tan_half * aspect);
                const float ndc_y = ROW_Y[index / 3] / (CAMERA_DISTANCE * tan_half);
                const float dx = (static_cast<float>(x) + 0.5f) - (ndc_x * 0.5f + 0.5f) * static_cast<float>(WIDTH);
                const float dy = (static_cast<float>(y) + 0.5f) - (0.5f - ndc_y * 0.5f) * static_cast<float>(HEIGHT);
                const float distance = std::sqrt(dx * dx + dy * dy);
                if (distance <= radius_px * 0.95f - 2.0f)
                {
                    sums[index] += value;
                    ++counts[index];
                }
                if (distance <= radius_px * 1.1f + 2.0f)
                {
                    outside = false;
                }
            }
            if (outside)
            {
                background_sum += value;
                ++background_count;
            }
        }
    }
    REQUIRE(background_count > 0);
    const double background = background_sum / background_count;
    CHECK(background == doctest::Approx(1.0).epsilon(0.001));
    const double tolerance = Tests::GetTolerance("white_furnace");
    for (size_t index = 0; index < 6; ++index)
    {
        REQUIRE(counts[index] > 0);
        const double mean = sums[index] / counts[index];
        MESSAGE(std::format("path tracer furnace: sphere {} = {:.4f}, background = {:.4f}", index, mean, background));
        CHECK(std::abs(mean / background - 1.0) <= tolerance);
    }
    CHECK(gpu.GetDevice().GetDebugMessageCount() == 0);
}

TEST_CASE("irradiance on a large plane under a uniform sky equals pi times the sky radiance (provisional 1%)")
{
    Tests::GpuTestContext gpu({.enable_gpu_based_validation = true});
    if (!Rhi::SupportsRayQuery(gpu.GetDevice()))
    {
        MESSAGE("DXR Tier 1.1 が無いので SKIP した");
        return;
    }
    Harness harness(gpu);

    // 半分の大きさが 1000 m の平面と、L = 1 の一様な空。平面のすぐ上の、上向きの点の放射照度は pi x L。
    RenderScene scene;
    scene.uniform_environment = Float3{1, 1, 1};
    AddMesh(scene, PLANE_MESH, MakeScaling({200.0f, 200.0f, 200.0f}), "");

    PathTracerSettings settings;
    settings.spp = 4096;
    settings.spp_per_frame = 256;
    settings.probe = PathTracerProbe{.position = {0, 1e-3f, 0}, .normal = {0, 1, 0}};
    const std::vector<float> pixels = RenderPathTraced(harness, scene, settings, 16, 16);

    double sum = 0.0;
    for (size_t index = 0; index < 16 * 16; ++index)
    {
        sum += pixels[index * 4];
        CHECK(pixels[index * 4 + 3] == 4096.0f);
    }
    const double irradiance = sum / (16 * 16);
    MESSAGE(std::format("path tracer: irradiance under a uniform sky = {:.5f} (expected {:.5f})", irradiance, PI));
    CHECK(std::abs(irradiance / PI - 1.0) <= Tests::GetTolerance("path_tracer_uniform_sky_irradiance"));
    CHECK(gpu.GetDevice().GetDebugMessageCount() == 0);
}

TEST_CASE("two 4096 spp images with different seeds differ by at most 1% (provisional)")
{
    constexpr uint32_t SIZE = 64;

    Tests::GpuTestContext gpu({.enable_gpu_based_validation = true});
    if (!Rhi::SupportsRayQuery(gpu.GetDevice()))
    {
        MESSAGE("DXR Tier 1.1 が無いので SKIP した");
        return;
    }
    Harness harness(gpu);
    const RenderScene scene = MakeCornellBox();

    // 赤と緑の .mat が引けること（引けないと白い箱になり、色の確認が意味を失う）。
    REQUIRE(harness.frames->BeginFrame().has_value());
    for (const RenderMaterialRef& reference : scene.materials)
    {
        CHECK(harness.materials->Find(reference.asset) != nullptr);
    }
    REQUIRE(harness.frames->EndFrame().has_value());
    REQUIRE(harness.frames->WaitIdle().has_value());

    PathTracerSettings settings;
    settings.mode = PathTracerMode::IndirectDiffuse;
    settings.spp = 4096;
    std::array<std::vector<float>, 2> images;
    for (uint32_t index = 0; index < 2; ++index)
    {
        settings.seed = index + 1;
        const std::vector<float> pixels = RenderPathTraced(harness, scene, settings, SIZE, SIZE);
        for (size_t pixel = 0; pixel < static_cast<size_t>(SIZE) * SIZE; ++pixel)
        {
            images[index].insert(images[index].end(),
                                 {pixels[pixel * 4], pixels[pixel * 4 + 1], pixels[pixel * 4 + 2]});
        }
    }

    // 左の壁（赤）のそばは赤く、右の壁（緑）のそばは緑になる（カメラの左右の向きも確かめる）。
    std::array<double, 2> left = {};
    std::array<double, 2> right = {};
    for (uint32_t y = 0; y < SIZE; ++y)
    {
        for (uint32_t x = 0; x < SIZE / 4; ++x)
        {
            left[0] += images[0][(static_cast<size_t>(y) * SIZE + x) * 3];
            left[1] += images[0][(static_cast<size_t>(y) * SIZE + x) * 3 + 1];
            right[0] += images[0][(static_cast<size_t>(y) * SIZE + (SIZE - 1 - x)) * 3];
            right[1] += images[0][(static_cast<size_t>(y) * SIZE + (SIZE - 1 - x)) * 3 + 1];
        }
    }
    CHECK(left[0] > left[1]);
    CHECK(right[1] > right[0]);

    const double difference = ComputeRelativeMeanError(images[0], images[1]);
    MESSAGE(std::format("path tracer: seed 1 と seed 2 の相対平均誤差 = {:.5f}", difference));
    CHECK(difference > 0.0);
    CHECK(difference <= Tests::GetTolerance("path_tracer_seed_difference"));
    CHECK(gpu.GetDevice().GetDebugMessageCount() == 0);
}
