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

// ---- 自動露出の CPU 側の式（FR-PP-03） ----

TEST_CASE("histogram bin follows the EV range and clamps outside values") // FR-PP-03
{
    using namespace SDEngine::RenderPipeline;
    // 範囲 -1〜15 EV（幅 16、1 ビン = 0.125 EV）。輝度 L の EV は log2(8 L)。
    CHECK(ComputeHistogramBin(0.0f, -1.0f, 15.0f) == 0);
    CHECK(ComputeHistogramBin(-1.0f, -1.0f, 15.0f) == 0);
    CHECK(ComputeHistogramBin(1e-6f, -1.0f, 15.0f) == 0);  // 範囲の下は 0
    CHECK(ComputeHistogramBin(1e9f, -1.0f, 15.0f) == 127); // 範囲の上は 127
    // EV 3（L = 1）は (3 - -1) / 16 * 128 = 32 番。ビンの中心（+0.0625 EV）を使う。
    CHECK(ComputeHistogramBin(std::exp2(3.0625f) / 8.0f, -1.0f, 15.0f) == 32);
    CHECK(ComputeHistogramBin(std::exp2(-0.9375f) / 8.0f, -1.0f, 15.0f) == 0);
    CHECK(ComputeHistogramBin(std::exp2(14.9375f) / 8.0f, -1.0f, 15.0f) == 127);
}

TEST_CASE("target EV averages the bins inside the percentile window") // FR-PP-03
{
    using namespace SDEngine::RenderPipeline;
    std::vector<uint32_t> bins(EXPOSURE_HISTOGRAM_BIN_COUNT, 0);
    // 空なら fallback。
    CHECK(ComputeTargetEv(bins, -1.0f, 15.0f, 40.0f, 90.0f, -10.0f, 20.0f, 0.0f, 7.0f) == doctest::Approx(7.0f));
    // 1 つのビンだけ（32 番、中心 EV = -1 + 32.5 / 8 = 3.0625）。
    bins[32] = 100;
    CHECK(ComputeTargetEv(bins, -1.0f, 15.0f, 40.0f, 90.0f, -10.0f, 20.0f, 0.0f, 7.0f) == doctest::Approx(3.0625f));
    // Compensation は引く。
    CHECK(ComputeTargetEv(bins, -1.0f, 15.0f, 40.0f, 90.0f, -10.0f, 20.0f, 1.0f, 7.0f) == doctest::Approx(2.0625f));
    // Limit に収める（Compensation を引く前）。
    CHECK(ComputeTargetEv(bins, -1.0f, 15.0f, 40.0f, 90.0f, 5.0f, 20.0f, 0.0f, 7.0f) == doctest::Approx(5.0f));
    // 窓の外のビンは数えない: 下の 40% は捨てる。0 番 40 個、64 番 60 個 → 窓 40〜100% は 64 番だけ。
    bins.assign(EXPOSURE_HISTOGRAM_BIN_COUNT, 0);
    bins[0] = 40;
    bins[64] = 60;
    CHECK(ComputeTargetEv(bins, -1.0f, 15.0f, 40.0f, 100.0f, -10.0f, 20.0f, 0.0f, 0.0f) ==
          doctest::Approx(-1.0f + 64.5f / 8.0f));
}

TEST_CASE("adapt EV moves exponentially and picks the speed by direction") // FR-PP-03
{
    using namespace SDEngine::RenderPipeline;
    CHECK(AdaptEv(5.0f, 5.0f, 1.0f, 3.0f, 1.0f) == doctest::Approx(5.0f));
    // 目標が大きい（暗所から明所）: 速度 3。
    CHECK(AdaptEv(0.0f, 10.0f, 0.1f, 3.0f, 1.0f) == doctest::Approx(10.0f * (1.0f - std::exp(-0.3f))));
    // 目標が小さい（明所から暗所）: 速度 1。
    CHECK(AdaptEv(10.0f, 0.0f, 0.1f, 3.0f, 1.0f) == doctest::Approx(10.0f - 10.0f * (1.0f - std::exp(-0.1f))));
    // 時間 0 なら動かない。
    CHECK(AdaptEv(1.0f, 9.0f, 0.0f, 3.0f, 1.0f) == doctest::Approx(1.0f));
}

TEST_CASE("metering weight is integer and depends on the mode") // FR-PP-03
{
    using namespace SDEngine::RenderPipeline;
    CHECK(ComputeMeteringWeight(0, 0.0f, 0.0f) == 1);
    CHECK(ComputeMeteringWeight(0, 0.5f, 0.5f) == 1);
    CHECK(ComputeMeteringWeight(1, 0.5f, 0.5f) == 1);
    CHECK(ComputeMeteringWeight(1, 0.9f, 0.5f) == 0);
    CHECK(ComputeMeteringWeight(2, 0.5f, 0.5f) == 4);
    CHECK(ComputeMeteringWeight(2, 0.9f, 0.9f) == 1);
}
