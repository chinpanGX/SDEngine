#include <cmath>
#include <limits>
#include <vector>

#include <doctest/doctest.h>

#include "RenderGraph/PassTimingAverager.h"

namespace
{
    namespace Rg = SDEngine::RenderGraph;

    constexpr const char* REFERENCE_ADAPTER = "NVIDIA RTX Spark N1X (6144-core Blackwell RTX GPU)";

    Rg::PassTimingResult MakeResult(std::vector<Rg::PassTimingAverage> passes, double frame_milliseconds)
    {
        return {.passes = std::move(passes), .frame_milliseconds = frame_milliseconds};
    }

    Rg::PassTimingAverage Pass(std::string name, double milliseconds)
    {
        return {.name = std::move(name), .average_milliseconds = milliseconds};
    }
}

TEST_CASE("PassTimingAverager averages each pass over the last 60 frames")
{
    Rg::PassTimingAverager averager(60);
    averager.SetPasses({"Depth", "Lit"}, {"Unused"});
    for (uint32_t frame = 0; frame < 120; ++frame)
    {
        // 窓から外れた古い値は平均に入らない。
        const double depth = (frame < 60) ? 9.0 : 1.0;
        const std::vector<Rg::PassTiming> timings = {{"Depth", depth}, {"Lit", 2.0}};
        averager.AddFrame(timings, depth + 2.0);
    }
    CHECK(averager.Get("Depth").average_milliseconds == doctest::Approx(1.0));
    CHECK(averager.Get("Lit").average_milliseconds == doctest::Approx(2.0));
    CHECK(averager.Get("Unused").is_culled);
    CHECK(averager.Get("Unused").average_milliseconds == 0.0);
    CHECK(averager.GetSampleCount() == 60);
}

TEST_CASE("PassTimingAverager averages every frame left after the discarded ones")
{
    CHECK(Rg::GetAveragedFrameCount(720, 120) == 600);
    CHECK(Rg::GetAveragedFrameCount(180, 120) == 60);
    CHECK(Rg::GetAveragedFrameCount(120, 120) == 0);
    CHECK(Rg::GetAveragedFrameCount(60, 120) == 0);

    const uint32_t frame_count = 720;
    const uint32_t discard_frames = 120;
    Rg::PassTimingAverager averager(Rg::GetAveragedFrameCount(frame_count, discard_frames));
    averager.SetPasses({"Depth"}, {});
    for (uint32_t frame = 0; frame < frame_count; ++frame)
    {
        // 捨てるフレームは重く、残りの前半と後半で値を変える。直近だけの平均なら 3.0 になる。
        const double depth = (frame < discard_frames) ? 100.0 : (frame < 420) ? 1.0 : 3.0;
        if (frame >= discard_frames)
        {
            const std::vector<Rg::PassTiming> timings = {{"Depth", depth}};
            averager.AddFrame(timings, depth);
        }
    }
    CHECK(averager.GetSampleCount() == 600);
    CHECK(averager.Get("Depth").average_milliseconds == doctest::Approx(2.0));
    CHECK(averager.GetFrameMilliseconds() == doctest::Approx(2.0));
}

TEST_CASE("PassTimingAverager averages over fewer frames before the window is full")
{
    Rg::PassTimingAverager averager(60);
    averager.SetPasses({"Depth"}, {});
    const std::vector<Rg::PassTiming> first = {{"Depth", 1.0}};
    const std::vector<Rg::PassTiming> second = {{"Depth", 3.0}};
    averager.AddFrame(first, 1.0);
    averager.AddFrame(second, 3.0);
    CHECK(averager.Get("Depth").average_milliseconds == doctest::Approx(2.0));
    CHECK(averager.GetSampleCount() == 2);
}

TEST_CASE("PassTimingAverager reports the frame time from the first and last timestamps")
{
    Rg::PassTimingAverager averager(60);
    averager.SetPasses({"Depth", "Lit"}, {});
    for (uint32_t frame = 0; frame < 10; ++frame)
    {
        const std::vector<Rg::PassTiming> timings = {{"Depth", 1.0}, {"Lit", 2.0}};
        averager.AddFrame(timings, 3.2);
    }
    CHECK(averager.GetTotalMilliseconds() == doctest::Approx(3.0));
    CHECK(averager.GetFrameMilliseconds() == doctest::Approx(3.2));
    CHECK(averager.GetRatio() == doctest::Approx(3.0 / 3.2));
}

TEST_CASE("PassTimingAverager counts a read-back frame only once")
{
    Rg::PassTimingAverager averager(60);
    averager.SetPasses({"Depth"}, {});
    const std::vector<Rg::PassTiming> timings = {{"Depth", 1.0}};
    averager.AddFrame(7, timings, 1.0);
    averager.AddFrame(7, timings, 1.0);
    averager.AddFrame(0, timings, 1.0);
    CHECK(averager.GetSampleCount() == 1);
    averager.AddFrame(8, timings, 1.0);
    CHECK(averager.GetSampleCount() == 2);
}

TEST_CASE("PassTimingAverager restarts only when the passes change")
{
    Rg::PassTimingAverager averager(60);
    averager.SetPasses({"Depth"}, {});
    const std::vector<Rg::PassTiming> timings = {{"Depth", 4.0}};
    averager.AddFrame(timings, 4.0);
    averager.SetPasses({"Depth", "Lit"}, {});
    CHECK(averager.GetSampleCount() == 0);
    CHECK(averager.Get("Depth").average_milliseconds == 0.0);
}

TEST_CASE("JudgePassTimings checks (a), (b) and the reference GPU")
{
    const auto good = MakeResult({Pass("Depth", 1.0), Pass("Lit", 2.0)}, 3.2);
    CHECK(Rg::JudgePassTimings(good, REFERENCE_ADAPTER).kind == Rg::JudgeKind::Pass);
    // 基準機でないときは、数値が良くても PASS に数えない。
    CHECK(Rg::JudgePassTimings(good, "Some Other GPU").kind == Rg::JudgeKind::Skip);

    const auto zero = MakeResult({Pass("Depth", 0.0), Pass("Lit", 2.0)}, 2.0);
    CHECK(Rg::JudgePassTimings(zero, REFERENCE_ADAPTER).kind == Rg::JudgeKind::Fail);

    const auto off = MakeResult({Pass("Depth", 1.0), Pass("Lit", 2.0)}, 4.0);
    CHECK(Rg::JudgePassTimings(off, REFERENCE_ADAPTER).kind == Rg::JudgeKind::Fail);
}

TEST_CASE("JudgePassTimings ignores culled passes and rejects non-finite times")
{
    auto culled = Pass("Unused", 0.0);
    culled.is_culled = true;
    const auto with_culled = MakeResult({Pass("Depth", 1.0), culled, Pass("Lit", 2.0)}, 3.0);
    CHECK(Rg::JudgePassTimings(with_culled, REFERENCE_ADAPTER).kind == Rg::JudgeKind::Pass);

    const auto not_a_number = MakeResult({Pass("Depth", std::nan("")), Pass("Lit", 2.0)}, 3.0);
    CHECK(Rg::JudgePassTimings(not_a_number, REFERENCE_ADAPTER).kind == Rg::JudgeKind::Fail);
    const auto infinite = MakeResult({Pass("Depth", std::numeric_limits<double>::infinity()), Pass("Lit", 2.0)}, 3.0);
    CHECK(Rg::JudgePassTimings(infinite, REFERENCE_ADAPTER).kind == Rg::JudgeKind::Fail);
}

TEST_CASE("JudgePassTimings accepts the edges of the 10 percent band")
{
    // 合計 3.0 ms に対して、フレームの差 3.3 ms は -9.1%、2.8 ms は +7.1%（どちらも範囲内）。3.4 ms は -11.8%。
    CHECK(Rg::JudgePassTimings(MakeResult({Pass("Depth", 1.0), Pass("Lit", 2.0)}, 3.3), REFERENCE_ADAPTER).kind ==
          Rg::JudgeKind::Pass);
    CHECK(Rg::JudgePassTimings(MakeResult({Pass("Depth", 1.0), Pass("Lit", 2.0)}, 3.4), REFERENCE_ADAPTER).kind ==
          Rg::JudgeKind::Fail);
    CHECK(Rg::JudgePassTimings(MakeResult({Pass("Depth", 1.0), Pass("Lit", 2.0)}, 2.8), REFERENCE_ADAPTER).kind ==
          Rg::JudgeKind::Pass);
}

TEST_CASE("the reference adapter is matched by the RTX Spark N1X name")
{
    CHECK(Rg::IsReferenceAdapter(REFERENCE_ADAPTER));
    CHECK_FALSE(Rg::IsReferenceAdapter("NVIDIA GeForce RTX 4090"));
}
