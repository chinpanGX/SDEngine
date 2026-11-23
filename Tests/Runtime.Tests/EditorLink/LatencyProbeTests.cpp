#include <array>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "EditorLink/LatencyProbe.h"

using SDEngine::EditorLink::LatencyProbe;

// NFR-10 受け入れ条件 2: N0（変更を反映したフレーム）と N1（変更が出た絵を Present したフレーム）の記録。
TEST_CASE("LatencyProbe pairs each change with the first presented frame that shows it")
{
    LatencyProbe probe(/*capacity_count=*/100);
    probe.OnChangeApplied(/*seq=*/1, /*frame=*/10);
    probe.OnPixelRead(/*frame=*/10, /*changed_from_before=*/false);
    probe.OnPixelRead(/*frame=*/11, /*changed_from_before=*/true);
    REQUIRE(probe.GetSamples().size() == 1);
    CHECK(probe.GetSamples()[0].seq == 1);
    CHECK(probe.GetSamples()[0].applied_frame == 10);
    CHECK(probe.GetSamples()[0].presented_frame == 11);
    CHECK(probe.GetSamples()[0].delay_frames == 1);
    CHECK_FALSE(probe.HasPending());
}

TEST_CASE("LatencyProbe records a delay of 0 when the same frame shows the change")
{
    LatencyProbe probe(100);
    probe.OnChangeApplied(1, 20);
    probe.OnPixelRead(20, true);
    REQUIRE(probe.GetSamples().size() == 1);
    CHECK(probe.GetSamples()[0].delay_frames == 0);
}

TEST_CASE("LatencyProbe ignores pixels read before the change was applied or without a pending change")
{
    LatencyProbe probe(100);
    // 待っている変更が無いあいだの変化は、組にならない。
    probe.OnPixelRead(5, true);
    CHECK(probe.GetSamples().empty());

    probe.OnChangeApplied(1, 10);
    // 変更より前のフレームの読み戻しは、変わっていても、この変更の結果ではない。
    probe.OnPixelRead(9, true);
    CHECK(probe.GetSamples().empty());
    CHECK(probe.HasPending());

    // 1 組になったあとの変化は、新しい組にならない。
    probe.OnPixelRead(12, true);
    probe.OnPixelRead(13, true);
    CHECK(probe.GetSamples().size() == 1);
}

TEST_CASE("LatencyProbe does not count a change that arrives while the previous one is still pending")
{
    LatencyProbe probe(100);
    probe.OnChangeApplied(1, 10);
    probe.OnChangeApplied(2, 11);
    CHECK(probe.GetDroppedCount() == 1);
    probe.OnPixelRead(12, true);
    REQUIRE(probe.GetSamples().size() == 1);
    CHECK(probe.GetSamples()[0].seq == 1);
}

TEST_CASE("LatencyProbe stops at the capacity")
{
    LatencyProbe probe(2);
    for (int32_t i = 0; i < 3; ++i)
    {
        probe.OnChangeApplied(i + 1, i * 10);
        probe.OnPixelRead(i * 10 + 1, true);
    }
    CHECK(probe.IsFull());
    CHECK(probe.GetSamples().size() == 2);
}

TEST_CASE("the median of the delays is computed over all samples")
{
    const std::array<int32_t, 4> even = {3, 1, 2, 2};
    CHECK(LatencyProbe::ComputeMedian(even) == doctest::Approx(2.0));
    const std::array<int32_t, 3> odd = {5, 0, 1};
    CHECK(LatencyProbe::ComputeMedian(odd) == doctest::Approx(1.0));
    const std::array<int32_t, 2> half = {1, 2};
    CHECK(LatencyProbe::ComputeMedian(half) == doctest::Approx(1.5));
    CHECK_FALSE(LatencyProbe::ComputeMedian({}).has_value());

    LatencyProbe probe(10);
    CHECK_FALSE(probe.GetMedianDelay().has_value());
    const std::array<int32_t, 3> delays = {0, 2, 1};
    int32_t frame = 0;
    for (const int32_t delay : delays)
    {
        probe.OnChangeApplied(1, frame);
        probe.OnPixelRead(frame + delay, true);
        frame += 10;
    }
    CHECK(probe.GetMedianDelay() == doctest::Approx(1.0));
}

TEST_CASE("LatencyProbe writes the samples as JSON")
{
    LatencyProbe probe(10);
    probe.OnChangeApplied(7, 3);
    probe.OnPixelRead(5, true);

    const nlohmann::json json = nlohmann::json::parse(probe.ToJson());
    REQUIRE(json["samples"].size() == 1);
    CHECK(json["samples"][0]["seq"] == 7);
    CHECK(json["samples"][0]["n0"] == 3);
    CHECK(json["samples"][0]["n1"] == 5);
    CHECK(json["samples"][0]["delay"] == 2);
    CHECK(json["median"] == doctest::Approx(2.0));
    CHECK(json["dropped"] == 0);
}
