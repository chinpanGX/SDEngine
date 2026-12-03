#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

#include <doctest/doctest.h>

#include "Common/RaytracingSupport.h"
#include "Common/GpuTestContext.h"
#include "Core/Log.h"
#include "RenderHardwareInterface/AccelerationStructure.h"
#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/RaytracingSupport.h"
#include "RenderHardwareInterface/Readback.h"

namespace
{
    using namespace SDEngine;
    namespace Rhi = SDEngine::RenderHardwareInterface;

    struct ProbeRay
    {
        float origin[3];
        float t_min;
        float direction[3];
        float t_max;
    };
    static_assert(sizeof(ProbeRay) == 32);
}

// DXR Tier 1.1 が無い PC では、理由を出して何もしない（FR-GI-01 の決めたこと 7）。
TEST_CASE("[rt] rays through a BLAS and TLAS hit a single triangle only inside it" *
          doctest::test_suite("RequiresRaytracing"))
{
    SDEngine::Tests::GpuTestContext gpu({.enable_gpu_based_validation = true});
    Rhi::Device& device = gpu.GetDevice();
    if (SDEngine::Tests::SkipWithoutRaytracing(device))
    {
        return;
    }

    // z=0 の平面にある三角形（原点を含む。xy は -1〜1 の直角三角形）。
    const std::array<float, 9> vertices = {-1.0f, -1.0f, 0.0f, 1.0f, -1.0f, 0.0f, -1.0f, 1.0f, 0.0f};
    const std::array<uint32_t, 3> indices = {0, 1, 2};
    const auto vertex_buffer =
        Rhi::Buffer::Create(device, {.size_bytes = sizeof(vertices), .heap = Rhi::BufferHeap::Upload, .stride = 12});
    const auto index_buffer =
        Rhi::Buffer::Create(device, {.size_bytes = sizeof(indices), .heap = Rhi::BufferHeap::Upload, .stride = 4});
    REQUIRE(vertex_buffer.has_value());
    REQUIRE(index_buffer.has_value());
    std::memcpy((*vertex_buffer)->Map().data(), vertices.data(), sizeof(vertices));
    std::memcpy((*index_buffer)->Map().data(), indices.data(), sizeof(indices));

    const auto blas = Rhi::BottomLevelAS::Create(device, {.vertices = vertex_buffer->get(),
                                                          .vertex_count = 3,
                                                          .vertex_stride = 12,
                                                          .indices = index_buffer->get(),
                                                          .index_count = 3});
    REQUIRE(blas.has_value());
    const auto tlas = Rhi::TopLevelAS::Create(device, 4, 1);
    REQUIRE(tlas.has_value());
    Rhi::TlasInstance instance;
    instance.transform[0][0] = 1.0f;
    instance.transform[1][1] = 1.0f;
    instance.transform[2][2] = 1.0f;
    instance.blas = blas->get();
    (*tlas)->SetInstances(0, std::span(&instance, 1));
    REQUIRE((*tlas)->CreateSrv(gpu.GetHeap()).has_value());

    // 当たる 2 本（三角形の中、辺のそば）と、外れる 2 本（三角形の外、TMax が手前で届かない）。
    const std::vector<ProbeRay> rays = {
        {{-0.5f, -0.5f, 2.0f}, 0.0f, {0.0f, 0.0f, -1.0f}, 100.0f},
        {{-0.9f, 0.8f, -3.0f}, 0.0f, {0.0f, 0.0f, 1.0f}, 100.0f},
        {{0.9f, 0.9f, 2.0f}, 0.0f, {0.0f, 0.0f, -1.0f}, 100.0f},
        {{-0.5f, -0.5f, 2.0f}, 0.0f, {0.0f, 0.0f, -1.0f}, 1.0f},
    };
    const uint32_t count = static_cast<uint32_t>(rays.size());

    const auto shader = gpu.GetCompiler().Compile(gpu.GetShaderPath("Raytracing/RayQueryProbe.hlsl"), "CSMain",
                                                  Rhi::ShaderStage::Compute);
    if (!shader)
    {
        FAIL(shader.error().message);
    }
    const auto pipeline = Rhi::ComputePipelineState::Create(device, gpu.GetRootSignature(), *shader);
    REQUIRE(pipeline.has_value());
    const auto ray_buffer = Rhi::Buffer::Create(
        device,
        {.size_bytes = rays.size() * sizeof(ProbeRay), .heap = Rhi::BufferHeap::Upload, .stride = sizeof(ProbeRay)});
    REQUIRE(ray_buffer.has_value());
    std::memcpy((*ray_buffer)->Map().data(), rays.data(), rays.size() * sizeof(ProbeRay));
    REQUIRE((*ray_buffer)->CreateSrv(gpu.GetHeap()).has_value());
    const auto output = Rhi::Buffer::Create(
        device,
        {.size_bytes = count * 4, .heap = Rhi::BufferHeap::Default, .stride = 4, .allow_unordered_access = true});
    REQUIRE(output.has_value());
    REQUIRE((*output)->CreateUav(gpu.GetHeap()).has_value());
    const auto readback = Rhi::ReadbackBuffer::CreateForBuffer(device, count * 4);
    REQUIRE(readback.has_value());

    const auto commands = Rhi::CommandList::Create(device);
    REQUIRE(commands.has_value());
    REQUIRE((*commands)->Begin().has_value());
    (*commands)->BuildBottomLevelAS(**blas);
    (*commands)->BuildTopLevelAS(**tlas, 0);
    (*commands)->SetDescriptorHeaps(gpu.GetHeap());
    (*commands)->SetComputePipeline(gpu.GetRootSignature(), **pipeline);
    std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> constants = {};
    constants[0] = (*ray_buffer)->GetSrvIndex();
    constants[1] = (*output)->GetUavIndex();
    constants[2] = count;
    constants[3] = (*tlas)->GetSrvIndex();
    (*commands)->SetComputeRootConstants(constants);
    (*commands)->Dispatch(1, 1, 1);
    (*commands)->CopyBufferToReadback(**output, **readback);
    REQUIRE((*commands)->End().has_value());
    REQUIRE(device.ExecuteAndWait(**commands).has_value());

    const auto bytes = (*readback)->Read();
    REQUIRE(bytes.has_value());
    std::array<uint32_t, 4> hits = {};
    std::memcpy(hits.data(), bytes->data(), sizeof(hits));
    CHECK(hits[0] == 1);
    CHECK(hits[1] == 1);
    CHECK(hits[2] == 0);
    CHECK(hits[3] == 0);
    CHECK(device.GetDebugMessageCount() == 0);
}
