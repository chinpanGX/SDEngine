#include <format>
#include <vector>

#include <doctest/doctest.h>

#include "Core/Log.h"
#include "RenderPipeline/DeferredTestFixture.h"
#include "RenderPipeline/Exposure.h"
#include "RenderPipeline/PostProcess/ExposureState.h"

// GPU のヒストグラムの度数が、CPU の計算と完全に一致する。
// 入力は RGBA8（0〜1 の範囲。Scene Color を現在の係数 0 -> 1 で割るので、値はそのまま輝度になる）。
TEST_CASE("the GPU exposure histogram matches the CPU histogram exactly for every metering mode")
{
    using namespace SDEngine;
    using namespace SDEngine::RenderPipeline;
    constexpr uint32_t WIDTH = 64;
    constexpr uint32_t HEIGHT = 48;
    std::vector<uint8_t> rgba(size_t{WIDTH} * HEIGHT * 4);
    for (uint32_t i = 0; i < WIDTH * HEIGHT; ++i)
    {
        const uint8_t value = static_cast<uint8_t>(1 + (i * 37) % 255);
        rgba[i * 4] = value;
        rgba[i * 4 + 1] = static_cast<uint8_t>(255 - value);
        rgba[i * 4 + 2] = static_cast<uint8_t>((value * 3) % 256);
        rgba[i * 4 + 3] = 255;
    }
    for (int32_t mode = 0; mode <= 2; ++mode)
    {
        // ヒストグラムは Adapt で 0 に戻るまで溜まり続けるので、モードごとに新しいフィクスチャで数える。
        Tests::DeferredFixture fixture(WIDTH, HEIGHT);
        const std::vector<uint32_t> gpu_bins = fixture.RunExposureHistogram(WIDTH, HEIGHT, rgba, mode);
        std::vector<uint32_t> cpu_bins(EXPOSURE_HISTOGRAM_BIN_COUNT, 0);
        for (uint32_t y = 0; y < HEIGHT; ++y)
        {
            for (uint32_t x = 0; x < WIDTH; ++x)
            {
                const size_t index = (size_t{y} * WIDTH + x) * 4;
                const float r = static_cast<float>(rgba[index]) / 255.0f;
                const float g = static_cast<float>(rgba[index + 1]) / 255.0f;
                const float b = static_cast<float>(rgba[index + 2]) / 255.0f;
                const float luminance = r * 0.2126f + g * 0.7152f + b * 0.0722f;
                const uint32_t bin =
                    ComputeHistogramBin(luminance, EXPOSURE_HISTOGRAM_EV_MIN, EXPOSURE_HISTOGRAM_EV_MAX);
                const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(WIDTH);
                const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(HEIGHT);
                cpu_bins[bin] += ComputeMeteringWeight(mode, u, v);
            }
        }
        REQUIRE(gpu_bins.size() == cpu_bins.size());
        uint32_t differing_bins = 0;
        for (size_t i = 0; i < cpu_bins.size(); ++i)
        {
            differing_bins += gpu_bins[i] != cpu_bins[i] ? 1u : 0u;
        }
        LogInfo(std::format("exposure histogram metering={} differing_bins={}", mode, differing_bins));
        CHECK(differing_bins == 0);
        CHECK(fixture.GetDebugMessageCount() == 0);
    }
}
