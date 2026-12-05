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
#include "Common/RaytracingSupport.h"
#include "Asset/AssetRegistry.h"
#include "Asset/BuiltinAssets.h"
#include "Common/GpuTestContext.h"
#include "Common/TestData.h"
#include "Common/Tolerances.h"
#include "Core/ImageCompare.h"
#include "Core/Math.h"
#include "Common/ReferenceRaycaster.h"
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
#include "RenderPipeline/PathTracerTestScene.h"
#include "Shaders/SurfaceCache/SurfaceCacheKey.h"
#include "Shaders/SurfaceCache/SurfaceCacheTypes.h"
#include "Core/AutoRegistry.h"
#include "Core/DebugPanel.h"
#include "RenderPipeline/RenderFeature.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheFeature.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheGlobalIllumination.h"
#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/SurfaceCache/SurfaceCache.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheDebugPanel.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheStatistics.h"

// SCGI のキャッシュ本体。パッチの表を読み戻して、赤い壁のそばの床の色かぶりを確かめる。
// シーンとハーネスをパストレーサのテストと共有するので、同じ名前空間に置く。
namespace PathTracerTestSupport
{
    // 画面に映る面の点は、CPU のレイキャスタで作る（G-Buffer を通さずにキャッシュだけを試すため）。
    static std::vector<SurfaceCacheSample> MakeCornellSamples(const RenderScene& scene, const Float3& eye,
                                                              uint32_t grid)
    {
        Tests::ReferenceRaycaster raycaster;
        const Asset::ModelData builtin = Asset::BuiltinAssets::CreateModelData();
        for (uint32_t index = 0; index < scene.meshes.size(); ++index)
        {
            const Asset::MeshPrimitive& primitive = builtin.meshes[scene.meshes[index].mesh].primitives[0];
            raycaster.AddMesh(primitive.vertices, primitive.indices, scene.meshes[index].world, index);
        }
        std::vector<SurfaceCacheSample> samples;
        const float tangent = std::tan(1.0471976f * 0.5f);
        const float size = static_cast<float>(grid);
        for (uint32_t y = 0; y < grid; ++y)
        {
            for (uint32_t x = 0; x < grid; ++x)
            {
                const float u = ((static_cast<float>(x) + 0.5f) / size * 2.0f - 1.0f) * tangent;
                const float v = (1.0f - (static_cast<float>(y) + 0.5f) / size * 2.0f) * tangent;
                const auto hit = raycaster.Raycast(eye, {u, v, 1.0f}, 1.0e-3, 1.0e3);
                if (!hit)
                {
                    continue;
                }
                const float distance = static_cast<float>(hit->t);
                SurfaceCacheSample sample;
                sample.position = {eye.x + u * distance, eye.y + v * distance, eye.z + distance};
                sample.distance = distance * std::sqrt(u * u + v * v + 1.0f);
                sample.normal = hit->normal;
                sample.valid = 1;
                samples.push_back(sample);
            }
        }
        return samples;
    }

    // GI パネルの Hash Occupancy（FR-DBG-11）。カウンタから読み戻した使用数が、パッチの表の生きたパッチの数と合う。
    TEST_CASE("SCGI hash occupancy statistics count the live patches of the table" *
              doctest::test_suite("RequiresRaytracing"))
    {
        Tests::GpuTestContext gpu({.enable_gpu_based_validation = true});
        if (SDEngine::Tests::SkipWithoutRaytracing(gpu.GetDevice()))
        {
            return;
        }
        constexpr uint32_t GRID = 64;
        constexpr uint32_t FRAME_COUNT = 4;
        const Float3 eye = {0.0f, 2.75f, -5.0f};
        Harness harness(gpu);
        const RenderScene scene = MakeCornellBox();
        const std::vector<SurfaceCacheSample> samples = MakeCornellSamples(scene, eye, GRID);
        REQUIRE(!samples.empty());

        auto raytracing = RaytracingScene::Create(gpu.GetDevice(), gpu.GetHeap(), 1, 64);
        REQUIRE(raytracing.has_value());
        auto cache = SurfaceCache::Create(gpu.GetDevice(), gpu.GetHeap(), gpu.GetRootSignature(), gpu.GetCompiler(),
                                          gpu.GetShaderPath("SurfaceCache/Allocate.hlsl").parent_path(), GRID * GRID,
                                          64, 16, 1u << 14);
        REQUIRE(cache.has_value());
        (*cache)->SetSamples(samples);
        auto statistics = SurfaceCacheStatistics::Create(gpu.GetDevice(), 1);
        REQUIRE(statistics.has_value());
        const uint64_t table_bytes = uint64_t{(*cache)->GetPatchCapacity()} * sizeof(PatchEntry);
        auto readback = Rhi::ReadbackBuffer::CreateForBuffer(gpu.GetDevice(), table_bytes);
        REQUIRE(readback.has_value());

        for (uint32_t frame = 0; frame < FRAME_COUNT; ++frame)
        {
            REQUIRE(harness.frames->BeginFrame().has_value());
            Rhi::CommandList& commands = harness.frames->GetCommandList();
            REQUIRE((*raytracing)->Update(commands, scene, harness.models, harness.materials.get(), 0).has_value());
            SurfaceCacheFrameInputs inputs;
            inputs.scene = &scene;
            inputs.raytracing = raytracing->get();
            inputs.models = harness.models;
            inputs.materials = harness.materials.get();
            inputs.camera_position = eye;
            inputs.size = 64.0f;
            inputs.ray_count = 8;
            (*cache)->Prepare(inputs);
            (*cache)->Record(commands);
            if (frame + 1 == FRAME_COUNT)
            {
                commands.CopyBufferToReadback((*cache)->GetPatchBuffer(), **readback);
                (*statistics)->Record(commands, **cache);
            }
            REQUIRE(harness.frames->EndFrame().has_value());
            REQUIRE(harness.frames->WaitIdle().has_value());
        }
        REQUIRE((*statistics)->Update().has_value());

        const auto bytes = (*readback)->Read();
        REQUIRE(bytes.has_value());
        REQUIRE(bytes->size() >= table_bytes);
        std::vector<PatchEntry> entries((*cache)->GetPatchCapacity());
        std::memcpy(entries.data(), bytes->data(), table_bytes);
        uint32_t live = 0;
        for (const PatchEntry& entry : entries)
        {
            if (entry.key != EMPTY_PATCH_KEY && entry.key != GetTombstonePatchKey())
            {
                ++live;
            }
        }
        REQUIRE(live > 0);
        CHECK((*statistics)->GetUsedPatches() == live);
        CHECK((*statistics)->GetPatchCapacity() == (*cache)->GetPatchCapacity());
        CHECK((*statistics)->GetOccupancy() ==
              doctest::Approx(static_cast<double>(live) / (*cache)->GetPatchCapacity()));
        CHECK(gpu.GetDevice().GetDebugMessageCount() == 0);
    }

    // Lighting ウィンドウの Reset Cache（FR-LGT-02）。GI パネルの resetCache を DebugSetWidget で押すと、次のフレームで
    // パッチの表が空になる。押したあとのフレームでは新しい点を渡さず、Allocate が作り直した分を数えないようにする。
    TEST_CASE("SCGI reset cache from the GI panel empties the patches on the next frame" *
              doctest::test_suite("RequiresRaytracing"))
    {
        Tests::GpuTestContext gpu({.enable_gpu_based_validation = true});
        if (SDEngine::Tests::SkipWithoutRaytracing(gpu.GetDevice()))
        {
            return;
        }
        constexpr uint32_t GRID = 64;
        constexpr uint32_t FRAME_COUNT = 4;
        const Float3 eye = {0.0f, 2.75f, -5.0f};
        Harness harness(gpu);
        const RenderScene scene = MakeCornellBox();
        const std::vector<SurfaceCacheSample> samples = MakeCornellSamples(scene, eye, GRID);
        REQUIRE(!samples.empty());

        auto raytracing = RaytracingScene::Create(gpu.GetDevice(), gpu.GetHeap(), 1, 64);
        REQUIRE(raytracing.has_value());
        auto cache = SurfaceCache::Create(gpu.GetDevice(), gpu.GetHeap(), gpu.GetRootSignature(), gpu.GetCompiler(),
                                          gpu.GetShaderPath("SurfaceCache/Allocate.hlsl").parent_path(), GRID * GRID,
                                          64, 16, 1u << 14);
        REQUIRE(cache.has_value());
        auto statistics = SurfaceCacheStatistics::Create(gpu.GetDevice(), 1);
        REQUIRE(statistics.has_value());
        const auto run_frame = [&](bool record_statistics) {
            REQUIRE(harness.frames->BeginFrame().has_value());
            Rhi::CommandList& commands = harness.frames->GetCommandList();
            REQUIRE((*raytracing)->Update(commands, scene, harness.models, harness.materials.get(), 0).has_value());
            SurfaceCacheFrameInputs inputs;
            inputs.scene = &scene;
            inputs.raytracing = raytracing->get();
            inputs.models = harness.models;
            inputs.materials = harness.materials.get();
            inputs.camera_position = eye;
            inputs.size = 64.0f;
            inputs.ray_count = 8;
            (*cache)->Prepare(inputs);
            (*cache)->Record(commands);
            if (record_statistics)
            {
                (*statistics)->Record(commands, **cache);
            }
            REQUIRE(harness.frames->EndFrame().has_value());
            REQUIRE(harness.frames->WaitIdle().has_value());
        };

        (*cache)->SetSamples(samples);
        for (uint32_t frame = 0; frame < FRAME_COUNT; ++frame)
        {
            run_frame(frame + 1 == FRAME_COUNT);
        }
        REQUIRE((*statistics)->Update().has_value());
        REQUIRE((*statistics)->GetUsedPatches() > 0);

        SurfaceCacheDebugSettings& settings = GetSurfaceCacheDebugSettings();
        settings = {};
        SDEngine::DebugPanels panels;
        SDEngine::IDebugPanel* panel = panels.Find("GI");
        REQUIRE(panel != nullptr);
        CHECK(panel->SetWidget("resetCache", true));
        REQUIRE(settings.reset_requested);
        // DeferredRenderer と同じ関数で受け取る（このテストには Resolve が無い）。
        CHECK(ConsumeSurfaceCacheReset(**cache, nullptr));
        CHECK_FALSE(settings.reset_requested);

        (*cache)->SetSamples({});
        run_frame(true);
        REQUIRE((*statistics)->Update().has_value());
        CHECK((*statistics)->GetUsedPatches() == 0);
        CHECK(gpu.GetDevice().GetDebugMessageCount() == 0);
        settings = {};
    }

    TEST_CASE("Cornell box floor patches near the red wall have R/G of at least 1.2" *
              doctest::test_suite("RequiresRaytracing"))
    {
        Tests::GpuTestContext gpu({.enable_gpu_based_validation = true});
        if (SDEngine::Tests::SkipWithoutRaytracing(gpu.GetDevice()))
        {
            return;
        }
        constexpr uint32_t GRID = 128;
        constexpr uint32_t FRAME_COUNT = 32;
        constexpr float CLIPMAP_SIZE = 64.0f;
        constexpr float RED_WALL_X = -2.75f;
        const Float3 eye = {0.0f, 2.75f, -5.0f};

        Harness harness(gpu);
        const RenderScene scene = MakeCornellBox();

        const std::vector<SurfaceCacheSample> samples = MakeCornellSamples(scene, eye, GRID);
        REQUIRE(!samples.empty());

        auto raytracing = RaytracingScene::Create(gpu.GetDevice(), gpu.GetHeap(), 1, 64);
        REQUIRE(raytracing.has_value());
        auto cache = SurfaceCache::Create(gpu.GetDevice(), gpu.GetHeap(), gpu.GetRootSignature(), gpu.GetCompiler(),
                                          gpu.GetShaderPath("SurfaceCache/Allocate.hlsl").parent_path(), GRID * GRID,
                                          64, 16, 1u << 18);
        REQUIRE(cache.has_value());
        (*cache)->SetSamples(samples);
        const uint64_t table_bytes = uint64_t{(*cache)->GetPatchCapacity()} * sizeof(PatchEntry);
        auto readback = Rhi::ReadbackBuffer::CreateForBuffer(gpu.GetDevice(), table_bytes);
        REQUIRE(readback.has_value());

        for (uint32_t frame = 0; frame < FRAME_COUNT; ++frame)
        {
            REQUIRE(harness.frames->BeginFrame().has_value());
            Rhi::CommandList& commands = harness.frames->GetCommandList();
            REQUIRE((*raytracing)->Update(commands, scene, harness.models, harness.materials.get(), 0).has_value());
            SurfaceCacheFrameInputs inputs;
            inputs.scene = &scene;
            inputs.raytracing = raytracing->get();
            inputs.models = harness.models;
            inputs.materials = harness.materials.get();
            inputs.camera_position = eye;
            inputs.size = CLIPMAP_SIZE;
            inputs.ray_count = 8;
            (*cache)->Prepare(inputs);
            (*cache)->Record(commands);
            if (frame + 1 == FRAME_COUNT)
            {
                commands.CopyBufferToReadback((*cache)->GetPatchBuffer(), **readback);
            }
            REQUIRE(harness.frames->EndFrame().has_value());
            REQUIRE(harness.frames->WaitIdle().has_value());
        }

        const auto bytes = (*readback)->Read();
        REQUIRE(bytes.has_value());
        REQUIRE(bytes->size() >= table_bytes);
        std::vector<PatchEntry> entries((*cache)->GetPatchCapacity());
        std::memcpy(entries.data(), bytes->data(), table_bytes);

        // 上向きで床の高さにあり、赤い壁（x = -2.75）からセル 1 つ分（最小 0.5 m）までのパッチを集める。
        double red = 0.0;
        double green = 0.0;
        uint32_t live = 0;
        uint32_t selected = 0;
        for (const PatchEntry& entry : entries)
        {
            if (entry.key == EMPTY_PATCH_KEY || entry.key == GetTombstonePatchKey())
            {
                continue;
            }
            ++live;
            const PatchKeyParts parts = DecodePatchKey(entry.key);
            if (entry.sample_count == 0 || parts.octant != kOctantUp || parts.cell.y != 0)
            {
                continue;
            }
            const float cell_size = GetPatchCellSize(parts.level, CLIPMAP_SIZE);
            const float center_x = (static_cast<float>(parts.cell.x) + 0.5f) * cell_size;
            if (center_x < RED_WALL_X || center_x > RED_WALL_X + std::max(cell_size, 0.5f))
            {
                continue;
            }
            red += entry.irradiance.x;
            green += entry.irradiance.y;
            ++selected;
        }
        MESSAGE("SCGI: live = " << live << ", 赤い壁のそばの床のパッチ = " << selected << ", R = " << red
                                << ", G = " << green);
        REQUIRE(selected > 0);
        REQUIRE(green > 0.0);
        CHECK(red / green >= Tests::GetTolerance("scgi_color_bleeding_red_over_green"));
        CHECK(gpu.GetDevice().GetDebugMessageCount() == 0);
    }
}
