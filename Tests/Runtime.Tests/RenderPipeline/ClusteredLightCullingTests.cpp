#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <format>
#include <memory>
#include <vector>

#include <doctest/doctest.h>

#include "Common/GpuTestContext.h"
#include "Core/Log.h"
#include "Core/Math.h"
#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderPipeline/Camera.h"
#include "RenderPipeline/ClusterGrid.h"
#include "RenderPipeline/Passes/ClusteredLightCullingPass.h"
#include "RenderPipeline/PunctualLights.h"
#include "RenderPipeline/RenderScene.h"

namespace
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;
    namespace Rhi = SDEngine::RenderHardwareInterface;

    constexpr uint32_t SCREEN_WIDTH = 640;
    constexpr uint32_t SCREEN_HEIGHT = 360;
    constexpr uint32_t FIXED_SEED = 20261123;

    // 固定のシードの乱数（LCG）。0〜1。
    float NextRandom(uint32_t& state)
    {
        state = state * 1664525u + 1013904223u;
        return static_cast<float>(state >> 8) / static_cast<float>(1u << 24);
    }

    // 平面の上に、Point と Spot を合わせて light_count 灯、固定のシードで散らす。上限を超えない密度にする。
    RenderScene MakeLightsScene(uint32_t light_count)
    {
        RenderScene scene;
        uint32_t state = FIXED_SEED;
        for (uint32_t index = 0; index < light_count; ++index)
        {
            RenderLight light;
            light.type = index % 4 == 3 ? RenderLightType::Spot : RenderLightType::Point;
            light.position = {(NextRandom(state) - 0.5f) * 40.0f, 0.5f + NextRandom(state) * 2.0f,
                              3.0f + NextRandom(state) * 60.0f};
            light.color = {NextRandom(state), NextRandom(state), NextRandom(state)};
            light.intensity = 2000.0f;
            light.range = 1.5f + NextRandom(state) * 1.5f;
            light.spot_angle = 40.0f + NextRandom(state) * 40.0f;
            light.inner_spot_angle = light.spot_angle * 0.7f;
            // 向きは、下向きに少し振る（to_light は -forward）。
            const float yaw = (NextRandom(state) - 0.5f) * 1.0f;
            light.to_light = {-yaw, 0.9f, -0.3f};
            const float length = std::sqrt(light.to_light.x * light.to_light.x + light.to_light.y * light.to_light.y +
                                           light.to_light.z * light.to_light.z);
            light.to_light = {light.to_light.x / length, light.to_light.y / length, light.to_light.z / length};
            scene.lights.push_back(light);
        }
        return scene;
    }

    // test_clustered_lights と同じ、固定のカメラ。
    Camera MakeFixedCamera()
    {
        Camera camera;
        camera.position = {0.0f, 3.0f, -6.0f};
        camera.near_plane = 0.1f;
        camera.far_plane = 100.0f;
        return camera;
    }

    // クラスタごとのライトの番号の集合（並べ替えた形）。
    using ClusterSets = std::vector<std::vector<uint32_t>>;

    ClusterSets BuildCpuReference(const Camera& camera, std::span<const PunctualLightGpu> lights)
    {
        const float aspect = static_cast<float>(SCREEN_WIDTH) / static_cast<float>(SCREEN_HEIGHT);
        const ClusterGrid grid({.near_plane = camera.near_plane,
                                .far_plane = camera.far_plane,
                                .tan_half_fov_y = std::tan(camera.fov_y * 0.5f),
                                .aspect = aspect});
        const Matrix4x4 view = camera.GetViewMatrix();
        std::vector<LightSphere> spheres;
        for (const PunctualLightGpu& light : lights)
        {
            spheres.push_back(ComputeLightBoundingSphere(light, view));
        }
        ClusterSets sets(CLUSTER_COUNT);
        for (uint32_t cluster = 0; cluster < CLUSTER_COUNT; ++cluster)
        {
            const ClusterBounds bounds = grid.ComputeClusterBounds(cluster);
            for (uint32_t index = 0; index < spheres.size(); ++index)
            {
                if (SphereIntersectsBounds(spheres[index], bounds.min, bounds.max))
                {
                    sets[cluster].push_back(index);
                }
            }
        }
        return sets;
    }
}

TEST_CASE("GPU cluster light lists equal the CPU reference for the clustered lights scene")
{
    SDEngine::Tests::GpuTestContext gpu({.enable_gpu_based_validation = true});
    Rhi::Device& device = gpu.GetDevice();

    const RenderScene scene = MakeLightsScene(1024);
    std::vector<PunctualLightGpu> lights(MAX_PUNCTUAL_LIGHTS);
    const uint32_t light_count = PackPunctualLights(scene, lights);
    lights.resize(light_count);
    REQUIRE(light_count == 1024);

    const Camera camera = MakeFixedCamera();
    ClusterConstants constants;
    constants.view = camera.GetViewMatrix();
    constants.tan_half_fov_y = std::tan(camera.fov_y * 0.5f);
    constants.aspect = static_cast<float>(SCREEN_WIDTH) / static_cast<float>(SCREEN_HEIGHT);
    constants.near_plane = camera.near_plane;
    constants.far_plane = camera.far_plane;
    constants.light_count = light_count;
    constants.screen_width = SCREEN_WIDTH;
    constants.screen_height = SCREEN_HEIGHT;

    // アップロードのリングの代わりに、定数とライトの並びを書いたアップロードのバッファを、バイトアドレスで読ませる。
    const uint64_t input_size = sizeof(ClusterConstants) + lights.size() * sizeof(PunctualLightGpu);
    const auto input = Rhi::Buffer::Create(device, {.size_bytes = input_size, .heap = Rhi::BufferHeap::Upload});
    REQUIRE(input.has_value());
    std::byte* const mapped = (*input)->Map().data();
    std::memcpy(mapped, &constants, sizeof(constants));
    std::memcpy(mapped + sizeof(ClusterConstants), lights.data(), lights.size() * sizeof(PunctualLightGpu));
    REQUIRE((*input)->CreateSrv(gpu.GetHeap()).has_value());

    auto culler = ClusteredLightCuller::Create(device, gpu.GetHeap(), gpu.GetRootSignature(), 2);
    REQUIRE(culler.has_value());
    const auto readback = Rhi::ReadbackBuffer::CreateForBuffer(device, CLUSTER_BUFFER_SIZE);
    REQUIRE(readback.has_value());

    const auto commands = Rhi::CommandList::Create(device);
    REQUIRE(commands.has_value());
    REQUIRE((*commands)->Begin().has_value());
    (*commands)->SetDescriptorHeaps(gpu.GetHeap());
    (*culler)->Record(**commands, gpu.GetRootSignature(), (*input)->GetSrvIndex(), 0, sizeof(ClusterConstants), 0);
    (*culler)->RecordCopyToReadback(**commands, **readback);
    REQUIRE((*commands)->End().has_value());
    REQUIRE(device.ExecuteAndWait(**commands).has_value());

    const auto bytes = (*readback)->Read();
    REQUIRE(bytes.has_value());
    REQUIRE(bytes->size() >= CLUSTER_BUFFER_SIZE);
    const auto load = [&](uint64_t offset) {
        uint32_t value = 0;
        std::memcpy(&value, bytes->data() + offset, sizeof(value));
        return value;
    };

    const ClusterSets cpu_sets = BuildCpuReference(camera, lights);
    uint32_t mismatched_clusters = 0;
    uint32_t max_count = 0;
    for (uint32_t cluster = 0; cluster < CLUSTER_COUNT; ++cluster)
    {
        const uint32_t count = load(CLUSTER_COUNTS_OFFSET + uint64_t{cluster} * 4);
        max_count = std::max(max_count, count);
        std::vector<uint32_t> gpu_set;
        for (uint32_t slot = 0; slot < std::min(count, MAX_LIGHTS_PER_CLUSTER); ++slot)
        {
            gpu_set.push_back(load(CLUSTER_INDICES_OFFSET + (uint64_t{cluster} * MAX_LIGHTS_PER_CLUSTER + slot) * 4));
        }
        std::sort(gpu_set.begin(), gpu_set.end());
        if (gpu_set != cpu_sets[cluster])
        {
            ++mismatched_clusters;
        }
    }
    LogInfo(
        std::format("clustered lights: max lights in a cluster = {}, limit = {}", max_count, MAX_LIGHTS_PER_CLUSTER));
    CHECK(mismatched_clusters == 0);
    CHECK(load(CLUSTER_DROPPED_OFFSET) == 0);
    CHECK(max_count < MAX_LIGHTS_PER_CLUSTER);

    // 捨てた数の読み戻し（枠 0）。
    (*culler)->CollectSlot(0);
    CHECK((*culler)->GetStats().is_valid);
    CHECK((*culler)->GetStats().dropped_light_count == 0);
    CHECK(device.GetDebugMessageCount() == 0);
}
