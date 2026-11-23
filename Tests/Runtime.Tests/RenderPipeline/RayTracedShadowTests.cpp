#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <memory>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/BuiltinAssets.h"
#include "Common/AllocationCounter.h"
#include "Common/GpuTestContext.h"
#include "Common/ReferenceRaycaster.h"
#include "Common/Tolerances.h"
#include "Core/Log.h"
#include "Core/Math.h"
#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderHardwareInterface/RaytracingSupport.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderPipeline/Camera.h"
#include "RenderPipeline/ModelUploader.h"
#include "RenderPipeline/Passes/RayTracedShadowPass.h"
#include "RenderPipeline/RaytracingScene.h"
#include "RenderPipeline/RenderScene.h"
#include "RenderPipeline/TextureUploader.h"
#include "DeferredTestFixture.h"

// Directional Light への RT の影（FR-GI-01）の確かめ。幾何は、平面（20 m）と、x=-2 の箱（1 m）と、x=+2 の球（直径 1
// m）。 カメラは高さ 6 m から真下を向く。

namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;
    namespace Rhi = SDEngine::RenderHardwareInterface;
    using SDEngine::Tests::ReferenceRaycaster;

    constexpr uint32_t IMAGE_SIZE = 256;
    constexpr float CAMERA_HEIGHT = 6.0f;
    constexpr float FOV_Y = 1.0471976f;
    // 内蔵のモデルのメッシュの番号（Cube、Sphere、Plane の順）。
    constexpr uint32_t CUBE = 0;
    constexpr uint32_t SPHERE = 1;
    constexpr uint32_t PLANE = 2;
    // 影のレイの TMax（m）。
    constexpr double SHADOW_T_MAX = 1000.0;

    [[nodiscard]] Float3 MakeSunDirection()
    {
        // 仰角 40 度、方位 30 度。面から光源へ向かう向き。
        const float elevation = 40.0f * 3.14159265f / 180.0f;
        const float azimuth = 30.0f * 3.14159265f / 180.0f;
        return {std::cos(elevation) * std::sin(azimuth), std::sin(elevation), std::cos(elevation) * std::cos(azimuth)};
    }

    [[nodiscard]] RenderScene MakeScene(float sun_intensity)
    {
        RenderScene scene;
        const auto add = [&scene](uint32_t mesh, const Matrix4x4& world) {
            RenderMeshItem item;
            item.world = world;
            item.previous_world = world;
            item.model = 0;
            item.mesh = mesh;
            scene.meshes.push_back(item);
        };
        // 平面が先（ReferenceRaycaster の instance 0 と対応する）。
        add(PLANE, MakeScaling({2.0f, 1.0f, 2.0f}));
        add(CUBE, MakeTranslation({-2.0f, 0.5f, 0.0f}));
        add(SPHERE, MakeTranslation({2.0f, 0.5f, 0.0f}));
        RenderLight sun;
        sun.type = RenderLightType::Directional;
        sun.to_light = MakeSunDirection();
        sun.intensity = sun_intensity;
        sun.cast_shadows = true;
        scene.lights.push_back(sun);
        RenderCamera camera;
        camera.camera = Camera::LookAt({0.0f, CAMERA_HEIGHT, 0.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f});
        camera.camera.fov_y = FOV_Y;
        scene.camera = camera;
        return scene;
    }

    // 画素 (x, y) の中心を通る、真下を向くカメラのレイの向き（単位。画像の右が +X、上が +Z）。
    [[nodiscard]] Float3 PixelDirection(uint32_t x, uint32_t y)
    {
        const float tangent = std::tan(FOV_Y * 0.5f);
        const float ndc_x = (static_cast<float>(x) + 0.5f) / static_cast<float>(IMAGE_SIZE) * 2.0f - 1.0f;
        const float ndc_y = 1.0f - (static_cast<float>(y) + 0.5f) / static_cast<float>(IMAGE_SIZE) * 2.0f;
        const Float3 direction = {ndc_x * tangent, -1.0f, ndc_y * tangent};
        const float length =
            std::sqrt(direction.x * direction.x + direction.y * direction.y + direction.z * direction.z);
        return {direction.x / length, direction.y / length, direction.z / length};
    }

    // シェーダ（RayTracedShadow.hlsl）と同じ、レイの始点のずらし方。
    [[nodiscard]] Float3 OffsetOrigin(const RayTracedShadowSample& sample)
    {
        const float offset = std::max(0.001f, 0.01f * sample.distance / 10.0f);
        return {sample.position.x + sample.normal.x * offset, sample.position.y + sample.normal.y * offset,
                sample.position.z + sample.normal.z * offset};
    }

    // GPU を使い終えてから、リソースを壊す。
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
}

TEST_CASE("[rt] ray traced shadows match a CPU reference and the cascaded shadow map")
{
    Tests::GpuTestContext gpu({.enable_gpu_based_validation = true});
    Rhi::Device& device = gpu.GetDevice();
    if (!Rhi::SupportsRayQuery(device))
    {
        MESSAGE("DXR Tier 1.1 が無いので SKIP した");
        return;
    }

    // --- CPU 側の幾何と、画素ごとのサンプル ---
    const Asset::ModelData builtin = Asset::BuiltinAssets::CreateModelData();
    const RenderScene scene = MakeScene(100000.0f);
    ReferenceRaycaster raycaster;
    for (uint32_t index = 0; index < scene.meshes.size(); ++index)
    {
        const Asset::MeshPrimitive& primitive = builtin.meshes[scene.meshes[index].mesh].primitives[0];
        raycaster.AddMesh(primitive.vertices, primitive.indices, scene.meshes[index].world, index);
    }
    const Float3 to_light = scene.lights[0].to_light;
    const Float3 eye = scene.camera->camera.position;

    std::vector<RayTracedShadowSample> samples(static_cast<size_t>(IMAGE_SIZE) * IMAGE_SIZE);
    std::vector<uint32_t> instances(samples.size(), 0xFFFFFFFFu);
    std::vector<uint32_t> expected(samples.size(), 0);
    for (uint32_t y = 0; y < IMAGE_SIZE; ++y)
    {
        for (uint32_t x = 0; x < IMAGE_SIZE; ++x)
        {
            const size_t index = static_cast<size_t>(y) * IMAGE_SIZE + x;
            const Float3 direction = PixelDirection(x, y);
            const auto hit = raycaster.Raycast(eye, direction, 0.0, 1000.0);
            if (!hit)
            {
                continue;
            }
            RayTracedShadowSample& sample = samples[index];
            sample.position = {eye.x + direction.x * static_cast<float>(hit->t),
                               eye.y + direction.y * static_cast<float>(hit->t),
                               eye.z + direction.z * static_cast<float>(hit->t)};
            sample.distance = static_cast<float>(hit->t);
            sample.normal = hit->normal;
            sample.valid = 1;
            instances[index] = hit->instance;
            expected[index] = raycaster.Occluded(OffsetOrigin(sample), to_light, 0.0, SHADOW_T_MAX) ? 0u : 1u;
        }
    }
    const size_t geometry_pixels = static_cast<size_t>(
        std::count_if(samples.begin(), samples.end(), [](const RayTracedShadowSample& s) { return s.valid != 0; }));
    REQUIRE(geometry_pixels == samples.size());

    // --- GPU ---
    auto frames = Rhi::FrameResources::Create(device);
    REQUIRE(frames.has_value());
    FrameGuard guard{frames->get()};
    RenderPipeline::TextureUploader textures(device, gpu.GetHeap(), **frames);
    RenderPipeline::ModelUploader models(device, gpu.GetHeap(), **frames, textures);

    auto raytracing = RaytracingScene::Create(device, gpu.GetHeap(), 1, 16);
    REQUIRE(raytracing.has_value());
    auto pass = RayTracedShadowPass::Create(device, gpu.GetRootSignature(), gpu.GetCompiler(),
                                            gpu.GetShaderPath("Raytracing/RayTracedShadow.hlsl"));
    if (!pass)
    {
        FAIL("RayTracedShadow.hlsl のコンパイルかパイプラインの作成に失敗した");
    }

    const uint32_t count = static_cast<uint32_t>(samples.size());
    auto sample_buffer = Rhi::Buffer::Create(device, {.size_bytes = count * sizeof(RayTracedShadowSample),
                                                      .heap = Rhi::BufferHeap::Upload,
                                                      .stride = sizeof(RayTracedShadowSample)});
    REQUIRE(sample_buffer.has_value());
    std::memcpy((*sample_buffer)->Map().data(), samples.data(), samples.size() * sizeof(RayTracedShadowSample));
    REQUIRE((*sample_buffer)->CreateSrv(gpu.GetHeap()).has_value());
    auto output = Rhi::Buffer::Create(
        device,
        {.size_bytes = count * 4, .heap = Rhi::BufferHeap::Default, .stride = 4, .allow_unordered_access = true});
    REQUIRE(output.has_value());
    REQUIRE((*output)->CreateUav(gpu.GetHeap()).has_value());
    auto readback = Rhi::ReadbackBuffer::CreateForBuffer(device, count * 4);
    REQUIRE(readback.has_value());

    REQUIRE((*frames)->BeginFrame().has_value());
    auto uploaded = models.Upload(builtin);
    REQUIRE(uploaded.has_value());
    const GpuModel model = std::move(*uploaded);
    Rhi::CommandList& commands = (*frames)->GetCommandList();
    REQUIRE((*raytracing)->Update(commands, scene, std::span<const GpuModel>(&model, 1), 0).has_value());
    CHECK((*raytracing)->GetInstanceCount(0) == 3);
    (*pass)->Record(commands, gpu.GetHeap(), (*sample_buffer)->GetSrvIndex(), (*output)->GetUavIndex(), count,
                    (*raytracing)->GetTlas().GetSrvIndex(), to_light);
    commands.CopyBufferToReadback(**output, **readback);
    REQUIRE((*frames)->EndFrame().has_value());
    REQUIRE((*frames)->WaitIdle().has_value());

    const auto bytes = (*readback)->Read();
    REQUIRE(bytes.has_value());
    std::vector<uint32_t> traced(samples.size());
    std::memcpy(traced.data(), bytes->data(), traced.size() * sizeof(uint32_t));

    // 受け入れ条件 1: CPU の参照と、不一致の画素の割合が許容値以下。
    size_t mismatches = 0;
    size_t shadowed = 0;
    for (size_t index = 0; index < traced.size(); ++index)
    {
        mismatches += traced[index] != expected[index] ? 1 : 0;
        shadowed += expected[index] == 0 ? 1 : 0;
    }
    // 影が 1 つも無い、または全部が影のシーンは、比べる意味が無い。
    CHECK(shadowed > traced.size() / 50);
    CHECK(shadowed < traced.size() / 2);
    const double cpu_ratio = static_cast<double>(mismatches) / static_cast<double>(traced.size());
    LogInfo(std::format("RT の影と CPU の参照の不一致: {} / {} ({:.5f})。影の画素 {}", mismatches, traced.size(),
                        cpu_ratio, shadowed));
    CHECK(cpu_ratio <= Tests::GetTolerance("rt_shadow_vs_cpu"));

    // NFR-11: BLAS を作ったあとの毎フレームの更新は、ヒープを確保しない。
    {
        REQUIRE((*frames)->BeginFrame().has_value());
        textures.Collect();
        models.Collect();
        Rhi::CommandList& next = (*frames)->GetCommandList();
        const uint64_t before = Tests::GetThreadAllocationCount();
        REQUIRE((*raytracing)->Update(next, scene, std::span<const GpuModel>(&model, 1), 0).has_value());
        REQUIRE((*raytracing)->Update(next, scene, std::span<const GpuModel>(&model, 1), 0).has_value());
        const uint64_t allocations = Tests::GetThreadAllocationCount() - before;
        CHECK(allocations == 0);
        REQUIRE((*frames)->EndFrame().has_value());
        REQUIRE((*frames)->WaitIdle().has_value());
    }

    // 受け入れ条件 2: CSM（Deferred の影）と比べる。CSM の影の有無は、「影あり」「影なし」「太陽なし」の 3
    // 回の描画から、 太陽の寄与の割合（0〜1）を求め、0.5 で二値にする。平面の画素だけを比べる（箱と球の側面は、CSM
    // のバイアスの 影響が大きく、比べる対象にしない）。
    // RT の描画までに、Debug Layer のメッセージは 0。2 台目のデバイス（DeferredFixture）の作成の警告 989 が
    // こちらのデバイスのコールバックにも届くので、作成の前に確かめる。
    CHECK(device.GetDebugMessageCount() == 0);
    Tests::DeferredFixture fixture(IMAGE_SIZE, IMAGE_SIZE);
    RenderScene with_shadow = MakeScene(100000.0f);
    RenderScene without_shadow = with_shadow;
    without_shadow.lights[0].cast_shadows = false;
    RenderScene no_sun = with_shadow;
    no_sun.lights[0].intensity = 0.0f;
    no_sun.lights[0].cast_shadows = false;
    const Tests::DeferredFrame csm = fixture.Render(with_shadow);
    const Tests::DeferredFrame full = fixture.Render(without_shadow);
    const Tests::DeferredFrame ambient = fixture.Render(no_sun);
    CHECK(fixture.GetDebugMessageCount() == 0);

    size_t ground_pixels = 0;
    size_t csm_mismatches = 0;
    for (uint32_t y = 0; y < IMAGE_SIZE; ++y)
    {
        for (uint32_t x = 0; x < IMAGE_SIZE; ++x)
        {
            const size_t index = static_cast<size_t>(y) * IMAGE_SIZE + x;
            if (instances[index] != 0)
            {
                continue;
            }
            const float range = full.scene_color.At(x, y, 1) - ambient.scene_color.At(x, y, 1);
            if (range <= 0.0f)
            {
                continue;
            }
            const float sun_fraction = (csm.scene_color.At(x, y, 1) - ambient.scene_color.At(x, y, 1)) / range;
            const uint32_t csm_lit = sun_fraction >= 0.5f ? 1u : 0u;
            ++ground_pixels;
            csm_mismatches += csm_lit != traced[index] ? 1 : 0;
        }
    }
    REQUIRE(ground_pixels > 0);
    const double csm_ratio = static_cast<double>(csm_mismatches) / static_cast<double>(ground_pixels);
    LogInfo(std::format("RT の影と CSM の不一致（平面の画素）: {} / {} ({:.5f})", csm_mismatches, ground_pixels,
                        csm_ratio));
    CHECK(csm_ratio <= Tests::GetTolerance("rt_shadow_vs_shadow_map"));
}
