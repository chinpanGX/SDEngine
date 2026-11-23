#include <algorithm>
#include <array>
#include <cstdint>

#include <doctest/doctest.h>

#include "Core/FrameStats.h"

// FR-DBG-02 受け入れ条件 1。値の取得。
TEST_CASE("FrameStats reports FPS and frame times from known inputs")
{
    SDEngine::FrameStats stats(/*history_length=*/8);
    for (uint32_t frame = 0; frame < 8; ++frame)
    {
        stats.AddFrame({.cpu_milliseconds = 10.0f, .gpu_milliseconds = 8.0f});
    }
    CHECK(stats.GetCpuMilliseconds() == doctest::Approx(10.0f));
    CHECK(stats.GetGpuMilliseconds() == doctest::Approx(8.0f));
    CHECK(stats.GetFps() == doctest::Approx(100.0f));
}

TEST_CASE("FrameStats FPS is the inverse of the average CPU time over the history")
{
    SDEngine::FrameStats stats(/*history_length=*/4);
    for (const float cpu : {5.0f, 15.0f, 5.0f, 15.0f})
    {
        stats.AddFrame({.cpu_milliseconds = cpu, .gpu_milliseconds = 0.0f});
    }
    CHECK(stats.GetFps() == doctest::Approx(100.0f));
    CHECK(SDEngine::FrameStats::kDefaultHistoryLength == 120);
    CHECK(SDEngine::FrameStats().GetHistoryLength() == 120);
}

TEST_CASE("FrameStats keeps the last N frames in order")
{
    SDEngine::FrameStats stats(/*history_length=*/4);
    for (uint32_t frame = 1; frame <= 6; ++frame)
    {
        stats.AddFrame(
            {.cpu_milliseconds = static_cast<float>(frame), .gpu_milliseconds = static_cast<float>(frame * 10)});
    }
    const std::array<float, 4> expected_cpu = {3.0f, 4.0f, 5.0f, 6.0f};
    const std::array<float, 4> expected_gpu = {30.0f, 40.0f, 50.0f, 60.0f};
    CHECK(std::ranges::equal(stats.GetCpuHistory(), expected_cpu));
    CHECK(std::ranges::equal(stats.GetGpuHistory(), expected_gpu));
    // 平均は履歴の窓だけ（3、4、5、6）。
    CHECK(stats.GetFps() == doctest::Approx(1000.0f / 4.5f));
}

TEST_CASE("FrameStats history is shorter than its length until it fills, and an empty one reports zero")
{
    SDEngine::FrameStats stats(/*history_length=*/4);
    CHECK(stats.GetFps() == 0.0f);
    CHECK(stats.GetCpuHistory().empty());
    stats.AddFrame({.cpu_milliseconds = 2.0f, .gpu_milliseconds = 1.0f});
    stats.AddFrame({.cpu_milliseconds = 4.0f, .gpu_milliseconds = 1.0f});
    const std::array<float, 2> expected = {2.0f, 4.0f};
    CHECK(std::ranges::equal(stats.GetCpuHistory(), expected));
    CHECK(stats.GetFps() == doctest::Approx(1000.0f / 3.0f));
}

TEST_CASE("FrameStats can run many more frames than its history without drifting")
{
    SDEngine::FrameStats stats(/*history_length=*/8);
    for (uint32_t frame = 0; frame < 100000; ++frame)
    {
        stats.AddFrame({.cpu_milliseconds = frame % 2 == 0 ? 0.1f : 20.1f, .gpu_milliseconds = 1.0f});
    }
    CHECK(stats.GetCpuHistory().size() == 8);
    CHECK(stats.GetFps() == doctest::Approx(1000.0f / 10.1f).epsilon(0.001));
}
