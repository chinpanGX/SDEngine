#include <algorithm>
#include <cmath>
#include <format>
#include <ranges>
#include <vector>

#include <doctest/doctest.h>

#include "Common/GpuTestContext.h"
#include "Common/Tolerances.h"
#include "Core/Log.h"
#include "Core/Math.h"
#include "RenderPipeline/Exposure.h"

namespace
{
    // 絞り N、シャッター速度 t、ISO S の格子（GPU には Float3 の x、y、z として渡す）。
    std::vector<SDEngine::Float3> MakeExposureSweep()
    {
        const float apertures[] = {1.4f, 2.0f, 2.8f, 4.0f, 5.6f, 8.0f, 11.0f, 16.0f, 22.0f};
        const float shutter_speeds[] = {1.0f / 8000.0f, 1.0f / 1000.0f, 1.0f / 125.0f, 1.0f / 30.0f,
                                        1.0f / 8.0f,    0.5f,           1.0f};
        const float isos[] = {50.0f, 100.0f, 200.0f, 400.0f, 800.0f, 1600.0f, 3200.0f, 6400.0f};
        std::vector<SDEngine::Float3> values;
        for (const float aperture : apertures)
        {
            for (const float shutter_speed : shutter_speeds)
            {
                for (const float iso : isos)
                {
                    values.push_back({aperture, shutter_speed, iso});
                }
            }
        }
        return values;
    }
}

TEST_CASE("EV100 and exposure follow the HDRP formula for known values")
{
    using namespace SDEngine::RenderPipeline;
    CHECK(ComputeEv100(16.0f, 0.01f, 100.0f) == doctest::Approx(std::log2(16.0f * 16.0f / 0.01f)));
    // f/1、1 s、ISO 100 は EV100 0。
    CHECK(ComputeEv100(1.0f, 1.0f, 100.0f) == doctest::Approx(0.0f));
    CHECK(ComputeExposureFromEv100(0.0f) == doctest::Approx(1.0f / 1.2f));
    // EV100 が 1 上がると露出係数は半分になる。
    CHECK(ComputeExposureFromEv100(1.0f) == doctest::Approx(ComputeExposureFromEv100(0.0f) * 0.5f));
    // 既定（f/16、1/200 s、ISO 200）は約 14.6。
    CHECK(ComputeEv100(16.0f, 0.005f, 200.0f) == doctest::Approx(14.644f).epsilon(0.001));
}

TEST_CASE("exposure from EV100 on the GPU matches the CPU within relative 1e-5") // FR-RND-02 受け入れ条件 2
{
    using namespace SDEngine::RenderPipeline;
    SDEngine::Tests::GpuTestContext gpu({.enable_gpu_based_validation = true});
    const std::vector<SDEngine::Float3> inputs = MakeExposureSweep();
    const std::vector<float> gpu_values =
        SDEngine::Tests::RunComputeAndReadBack<float>(gpu, "ExposureReadback.hlsl", inputs);
    REQUIRE(gpu_values.size() == inputs.size());
    float max_relative_error = 0.0f;
    for (const auto& [input, gpu_value] : std::views::zip(inputs, gpu_values))
    {
        const float cpu_value = ComputeExposureFromEv100(ComputeEv100(input.x, input.y, input.z));
        max_relative_error = std::max(max_relative_error, std::abs(gpu_value - cpu_value) / cpu_value);
    }
    SDEngine::LogInfo(std::format("exposure max relative error: {:e}", max_relative_error));
    CHECK(max_relative_error <= SDEngine::Tests::GetTolerance("exposure_ev100_gpu_cpu")); // 1e-5
    CHECK(gpu.GetDevice().GetDebugMessageCount() == 0);
}
