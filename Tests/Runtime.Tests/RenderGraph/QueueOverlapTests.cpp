#include <array>

#include <doctest/doctest.h>

#include "RenderGraph/GpuTimer.h"

namespace
{
    namespace Rg = SDEngine::RenderGraph;
    using Rg::ClockCalibration;
    using Rg::MeasureQueueOverlap;
    using Rg::PassTiming;
    using Rg::QueueType;
    using Rg::ToCommonTimeline;

    PassTiming MakeTiming(QueueType queue, double begin_us, double end_us)
    {
        return {.name = "Pass",
                .milliseconds = (end_us - begin_us) / 1000.0,
                .queue = queue,
                .begin_us = begin_us,
                .end_us = end_us};
    }
}

TEST_CASE("calibrated timestamps from two queues are placed on one timeline and their overlap is measured")
{
    const ClockCalibration direct{
        .gpu_ticks = 1000, .cpu_ticks = 50000, .gpu_frequency = 1'000'000, .cpu_frequency = 1'000'000};
    const ClockCalibration compute{
        .gpu_ticks = 4000, .cpu_ticks = 50000, .gpu_frequency = 2'000'000, .cpu_frequency = 1'000'000};
    const std::array<PassTiming, 2> timings{
        MakeTiming(QueueType::Graphics, ToCommonTimeline(direct, 1100), ToCommonTimeline(direct, 1300)),  // 100〜300 µs
        MakeTiming(QueueType::Compute, ToCommonTimeline(compute, 4400), ToCommonTimeline(compute, 4800)), // 200〜400 µs
    };
    CHECK(timings[0].end_us - timings[0].begin_us == doctest::Approx(200.0));
    CHECK(timings[1].begin_us - timings[0].begin_us == doctest::Approx(100.0));
    CHECK(MeasureQueueOverlap(timings) == doctest::Approx(100.0));
}

TEST_CASE("passes on the same queue never count as overlap")
{
    const std::array<PassTiming, 2> timings{
        MakeTiming(QueueType::Graphics, 100.0, 300.0),
        MakeTiming(QueueType::Graphics, 200.0, 400.0),
    };
    CHECK(MeasureQueueOverlap(timings) == doctest::Approx(0.0));
}

TEST_CASE("overlapping compute passes are counted once against the graphics queue")
{
    // Compute の 2 つのパスが重なっても、Graphics と同時に動いた時間は 1 回だけ数える。
    const std::array<PassTiming, 3> timings{
        MakeTiming(QueueType::Graphics, 0.0, 1000.0),
        MakeTiming(QueueType::Compute, 100.0, 300.0),
        MakeTiming(QueueType::Compute, 200.0, 400.0),
    };
    CHECK(MeasureQueueOverlap(timings) == doctest::Approx(300.0));
}
