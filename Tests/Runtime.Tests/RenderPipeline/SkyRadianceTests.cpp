#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <format>
#include <memory>
#include <vector>

#include <doctest/doctest.h>

#include "Common/GpuTestContext.h"
#include "Common/Tolerances.h"
#include "Core/Log.h"
#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/PipelineState.h"
#include "RenderHardwareInterface/Readback.h"
#include "RenderPipeline/AtmosphereLuts.h"
#include "RenderPipeline/EnvironmentCubeSchedule.h"
#include "RenderPipeline/AtmosphereParameters.h"
#include "RenderPipeline/AtmosphereReference.h"

namespace
{
    namespace Rhi = SDEngine::RenderHardwareInterface;
    using SDEngine::Tests::AtmosphereReference;
    using SDEngine::Tests::ReferenceVec3;

    constexpr double PI = 3.14159265358979323846;

    struct SkyDirection
    {
        double elevation_degrees;
        double azimuth_degrees; // 太陽の向き（+x）からの角度
    };

    // 地平線の上下、地平線の近く、高いところ、太陽の近くと反対を含む 16 方向（仰角 0 度ちょうどは避ける）。
    constexpr std::array<SkyDirection, 16> DIRECTIONS = {{{-30, 0},
                                                          {-10, 90},
                                                          {-10, 200},
                                                          {0.5, 0},
                                                          {0.5, 120},
                                                          {1, 45},
                                                          {1, 180},
                                                          {2, 300},
                                                          {5, 0},
                                                          {5, 90},
                                                          {15, 30},
                                                          {30, 160},
                                                          {45, 270},
                                                          {60, 0},
                                                          {75, 100},
                                                          {89, 0}}};

    ReferenceVec3 ToDirection(const SkyDirection& d)
    {
        const double e = d.elevation_degrees * PI / 180.0;
        const double a = d.azimuth_degrees * PI / 180.0;
        return {std::cos(e) * std::cos(a), std::sin(e), std::cos(e) * std::sin(a)};
    }

    SDEngine::RenderPipeline::AtmosphereParameters MakeParameters(double sun_elevation_degrees)
    {
        SDEngine::RenderPipeline::AtmosphereParameters p;
        const double e = sun_elevation_degrees * PI / 180.0;
        p.sun_direction = {static_cast<float>(std::cos(e)), static_cast<float>(std::sin(e)), 0.0f};
        p.sun_color = {1.0f, 1.0f, 1.0f};
        return p;
    }

    // GPU で LUT を作り、DIRECTIONS の空の放射輝度を Sky-View LUT から読み戻す。
    std::vector<std::array<float, 4>> RunGpu(SDEngine::Tests::GpuTestContext& gpu,
                                             const SDEngine::RenderPipeline::AtmosphereParameters& parameters)
    {
        Rhi::Device& device = gpu.GetDevice();
        auto luts = SDEngine::RenderPipeline::AtmosphereLuts::Create(
            device, gpu.GetHeap(), gpu.GetRootSignature(), gpu.GetCompiler(),
            gpu.GetShaderPath("Atmosphere.hlsl").parent_path());
        REQUIRE(luts.has_value());

        const auto shader = gpu.GetCompiler().Compile(gpu.GetShaderPath("AtmosphereReadback.hlsl"), "CSMain",
                                                      Rhi::ShaderStage::Compute);
        if (!shader)
        {
            FAIL(shader.error().message);
        }
        const auto pipeline = Rhi::ComputePipelineState::Create(device, gpu.GetRootSignature(), *shader);
        REQUIRE(pipeline.has_value());

        const auto packed = SDEngine::RenderPipeline::PackAtmosphereParameters(parameters);
        const auto params_buffer =
            Rhi::Buffer::Create(device, {.size_bytes = sizeof(packed), .heap = Rhi::BufferHeap::Upload, .stride = 16});
        REQUIRE(params_buffer.has_value());
        std::memcpy((*params_buffer)->Map().data(), packed.data(), sizeof(packed));
        REQUIRE((*params_buffer)->CreateSrv(gpu.GetHeap()).has_value());

        std::vector<std::array<float, 4>> directions;
        for (const SkyDirection& d : DIRECTIONS)
        {
            const ReferenceVec3 v = ToDirection(d);
            directions.push_back({static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z), 0.0f});
        }
        const uint32_t count = static_cast<uint32_t>(directions.size());
        const uint64_t bytes = uint64_t{count} * 16;
        const auto input_buffer =
            Rhi::Buffer::Create(device, {.size_bytes = bytes, .heap = Rhi::BufferHeap::Upload, .stride = 16});
        REQUIRE(input_buffer.has_value());
        std::memcpy((*input_buffer)->Map().data(), directions.data(), bytes);
        REQUIRE((*input_buffer)->CreateSrv(gpu.GetHeap()).has_value());

        const auto output_buffer = Rhi::Buffer::Create(
            device,
            {.size_bytes = bytes, .heap = Rhi::BufferHeap::Default, .stride = 16, .allow_unordered_access = true});
        REQUIRE(output_buffer.has_value());
        REQUIRE((*output_buffer)->CreateUav(gpu.GetHeap()).has_value());
        const auto readback = Rhi::ReadbackBuffer::CreateForBuffer(device, bytes);
        REQUIRE(readback.has_value());

        const auto commands = Rhi::CommandList::Create(device);
        REQUIRE(commands.has_value());
        REQUIRE((*commands)->Begin().has_value());
        (*commands)->SetDescriptorHeaps(gpu.GetHeap());
        (*luts)->RecordLuts(**commands, gpu.GetRootSignature(), (*params_buffer)->GetSrvIndex());
        SDEngine::RenderPipeline::EnvironmentCubeSchedule schedule;
        const auto step = schedule.Advance(false, true);
        (*luts)->RecordCube(**commands, gpu.GetRootSignature(), (*params_buffer)->GetSrvIndex(), step.faces, step.swap);

        (*commands)->SetComputePipeline(gpu.GetRootSignature(), **pipeline);
        std::array<uint32_t, Rhi::RootSignature::CONSTANT_COUNT> constants = {};
        constants[0] = (*params_buffer)->GetSrvIndex();
        constants[1] = (*input_buffer)->GetSrvIndex();
        constants[2] = (*output_buffer)->GetUavIndex();
        constants[3] = (*luts)->GetSkyView().GetUavIndex();
        constants[4] = count;
        (*commands)->SetComputeRootConstants(constants);
        (*commands)->Dispatch((count + 63) / 64, 1, 1);
        (*commands)->CopyBufferToReadback(**output_buffer, **readback);
        REQUIRE((*commands)->End().has_value());
        REQUIRE(device.ExecuteAndWait(**commands).has_value());

        const auto data = (*readback)->Read();
        REQUIRE(data.has_value());
        std::vector<std::array<float, 4>> result(count);
        std::memcpy(result.data(), data->data(), bytes);
        return result;
    }

    double RelativeError(double actual, double expected)
    {
        if (!std::isfinite(actual) || !std::isfinite(expected))
        {
            return 1e30; // NaN と無限大は必ず失敗にする
        }
        return std::abs(actual - expected) / std::max(std::abs(expected), 1e-6);
    }
}

TEST_CASE(
    "sky radiance on the GPU matches the CPU atmosphere reference within the tolerance") // FR-RND-05 受け入れ条件 4
{
    SDEngine::Tests::GpuTestContext gpu({.enable_gpu_based_validation = true});
    const double tolerance = SDEngine::Tests::GetTolerance("sky_radiance_relative");
    for (const double sun_elevation : {60.0, 15.0, 2.0})
    {
        const auto parameters = MakeParameters(sun_elevation);
        const AtmosphereReference reference(parameters, {});
        const auto actual = RunGpu(gpu, parameters);
        double max_error = 0.0;
        size_t worst = 0;
        for (size_t i = 0; i < DIRECTIONS.size(); ++i)
        {
            const auto expected = reference.Radiance(ToDirection(DIRECTIONS[i]));
            for (int c = 0; c < 3; ++c)
            {
                const double error = RelativeError(actual[i][c], expected[c]);
                if (error > max_error)
                {
                    max_error = error;
                    worst = i;
                }
            }
        }
        SDEngine::LogInfo(std::format("sky radiance sun {} deg: max relative error {:.4f} at direction {} (LUT {}x{})",
                                      sun_elevation, max_error, worst,
                                      SDEngine::RenderPipeline::AtmosphereLutSizes::SKY_VIEW_W,
                                      SDEngine::RenderPipeline::AtmosphereLutSizes::SKY_VIEW_H));
        CHECK_MESSAGE(max_error <= tolerance, "sun elevation ", sun_elevation, " worst direction ", worst);
    }
    CHECK(gpu.GetDevice().GetDebugMessageCount() == 0);
}

TEST_CASE("sky radiance CPU reference converges when the steps double") // 参照の信頼の確認
{
    const auto parameters = MakeParameters(60.0);
    const AtmosphereReference coarse(parameters, {.view = 256, .transmittance = 256});
    const AtmosphereReference fine(parameters, {.view = 512, .transmittance = 512});
    double max_error = 0.0;
    for (const SkyDirection& d : DIRECTIONS)
    {
        const auto a = coarse.Radiance(ToDirection(d));
        const auto b = fine.Radiance(ToDirection(d));
        for (int c = 0; c < 3; ++c)
        {
            max_error = std::max(max_error, RelativeError(a[c], b[c]));
        }
    }
    SDEngine::LogInfo(std::format("sky reference convergence max relative error: {:e}", max_error));
    CHECK(max_error < 1e-4);
}
