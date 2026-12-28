#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

#include <doctest/doctest.h>

#include "Scene/ParticleTestHelpers.h"

using SDEngine::Tests::EmissionRun;
using SDEngine::Tests::MakeBurst;
using SDEngine::Tests::MakeConstant;
using SDEngine::Tests::MakeLine;
using SDEngine::Tests::MakeTwoConstants;

TEST_CASE("ParticleEmission: rate over time")
{
    EmissionRun run;
    run.Start();
    CHECK(run.Advance(0.05f) == 0);
    CHECK(run.Advance(0.05f) == 1);
    CHECK(run.Advance(0.05f, 2) == 2);
    CHECK(run.Advance(0.05f, 6) == 5);

    run.Start();
    CHECK(run.Advance(1.0f) == 10);

    run.Start();
    CHECK(run.Advance(0.02f, 50) == 9);
}

TEST_CASE("ParticleEmission: the interval continues across cycles")
{
    EmissionRun run;
    run.system.duration = 1.0f;
    run.Start();
    CHECK(run.Advance(0.02f, 50) == 9);
    CHECK(run.Advance(0.02f) == 10);
    CHECK(run.Advance(0.02f, 49) == 19);

    run.system.duration = 0.25f;
    run.Start();
    CHECK(run.Advance(0.05f, 40) == 20);
}

TEST_CASE("ParticleEmission: a rate curve")
{
    EmissionRun run;
    run.system.duration = 1.0f;
    run.system.rate_over_time = MakeLine(21.0f);
    run.Start();
    CHECK(run.Advance(0.25f) == 0);
    REQUIRE(run.Advance(0.25f) == 2);
    CHECK(std::abs(0.5f - run.spawns[0].age - 0.2937f) < 0.001f);
    CHECK(std::abs(0.5f - run.spawns[1].age - 0.4206f) < 0.001f);
    CHECK(std::abs(run.spawns[0].cycle_progress - 0.2937f) < 0.001f);
    CHECK(run.Advance(0.25f) == 5);
    CHECK(run.Advance(0.25f) == 10);
    CHECK(run.Advance(0.25f) == 11);
}

TEST_CASE("ParticleEmission: a rate edited while playing")
{
    EmissionRun run;
    run.Start();
    const size_t before = run.Advance(0.05f, 41);
    CHECK(before >= 20);
    run.system.rate_over_time = MakeConstant(100.0f);
    CHECK(run.Advance(0.02f) <= before + 3);
}

TEST_CASE("ParticleEmission: bursts")
{
    EmissionRun run;
    run.system.rate_over_time = MakeConstant(0.0f);

    run.system.bursts = {MakeBurst(0.5f, 10.0f)};
    run.Start();
    CHECK(run.Advance(0.0f) == 0);
    CHECK(run.Advance(0.05f, 6) == 0);
    CHECK(run.Advance(0.05f, 6) == 10);

    run.system.bursts = {MakeBurst(0.0f, 2.0f)};
    run.system.bursts[0].cycles = 3;
    run.system.bursts[0].interval = 0.1f;
    run.Start();
    CHECK(run.Advance(0.0f) == 2);
    CHECK(run.Advance(0.05f, 2) == 4);
    CHECK(run.Advance(0.05f, 2) == 6);
    CHECK(run.Advance(0.05f, 20) == 6);

    run.system.duration = 1.0f;
    run.system.bursts = {MakeBurst(0.0f, 1.0f)};
    run.system.bursts[0].cycles = 0;
    run.system.bursts[0].interval = 0.5f;
    run.Start();
    CHECK(run.Advance(0.0f) == 1);
    CHECK(run.Advance(0.25f, 2) == 2);
    CHECK(run.Advance(0.25f) == 2);
    CHECK(run.Advance(0.25f) == 3);
    CHECK(run.Advance(0.25f, 2) == 4);
    CHECK(run.Advance(0.25f, 2) == 5);

    run.system.bursts = {MakeBurst(1.0f, 1.0f), MakeBurst(2.0f, 1.0f)};
    run.Start();
    CHECK(run.Advance(0.0f) == 0);
    CHECK(run.Advance(0.25f, 3) == 0);
    CHECK(run.Advance(0.25f) == 1);
    CHECK(run.Advance(0.25f, 6) == 2);
}

TEST_CASE("ParticleEmission: bursts with a probability")
{
    EmissionRun run;
    run.system.rate_over_time = MakeConstant(0.0f);
    run.system.bursts = {MakeBurst(0.0f, 10.0f)};
    run.system.bursts[0].cycles = 400;
    run.system.bursts[0].interval = 0.01f;
    run.system.bursts[0].probability = 0.5f;
    run.Start();
    run.Advance(0.0f);
    run.Advance(0.05f, 90);

    std::map<float, int> count_by_time;
    for (const auto& spawn : run.spawns)
    {
        ++count_by_time[spawn.cycle_progress];
    }
    CHECK(count_by_time.size() >= 160);
    CHECK(count_by_time.size() <= 240);
    CHECK(std::ranges::all_of(count_by_time, [](const auto& entry) { return entry.second == 10; }));
}

TEST_CASE("ParticleEmission: the start delay runs once")
{
    EmissionRun run;
    run.system.duration = 1.0f;
    run.system.start_delay = MakeConstant(0.5f);
    run.Start();
    CHECK(run.Advance(0.05f, 10) == 0);
    CHECK(run.emission.IsEmitting());
    // 待つのが 1 回だけなら、2.5 秒ぶん出る。周ごとに待つと、15 くらいになる。
    const size_t count = run.Advance(0.05f, 50);
    CHECK(count >= 24);
    CHECK(count <= 25);
}

TEST_CASE("ParticleEmission: a random rate")
{
    EmissionRun run;
    run.system.rate_over_time = MakeTwoConstants(0.0f, 1000.0f);
    run.Start();
    size_t min = SIZE_MAX;
    size_t max = 0;
    size_t previous = 0;
    for (int i = 0; i < 100; ++i)
    {
        const size_t total = run.Advance(0.02f, 5);
        min = std::min(min, total - previous);
        max = std::max(max, total - previous);
        previous = total;
    }
    CHECK(previous >= 4480);
    CHECK(previous <= 5520);
    CHECK(min < 40);
    CHECK(max > 60);

    run.Start();
    CHECK(run.Advance(0.02f, 500) == previous);
}

TEST_CASE("ParticleEmission: burst values out of range")
{
    const auto count = [](const SDEngine::Scene::ParticleBurst& burst) {
        EmissionRun run;
        run.system.rate_over_time = MakeConstant(0.0f);
        run.system.looping = false;
        run.system.duration = 1.0f;
        run.system.bursts = {burst};
        run.Start();
        return run.Advance(1.0f);
    };
    const auto one = MakeConstant(1.0f);
    const size_t unlimited = count({.time = 0.0f, .count = one, .cycles = 0, .interval = 0.0f});
    CHECK(unlimited >= 99);
    CHECK(unlimited <= 101);
    CHECK(count({.time = -1.0f, .count = one}) == 1);
    CHECK(count({.time = 0.0f, .count = one, .cycles = -1, .interval = 0.5f}) == 2);
    CHECK(count({.time = 0.0f, .count = one, .probability = 2.0f}) == 1);
    CHECK(count({.time = 0.0f, .count = one, .probability = -1.0f}) == 0);
    CHECK(count(MakeBurst(0.0f, -5.0f)) == 0);
}

TEST_CASE("ParticleEmission: duration and rate out of range")
{
    EmissionRun short_run;
    short_run.system.duration = 0.0f;
    short_run.system.rate_over_time = MakeConstant(0.0f);
    short_run.system.bursts = {MakeBurst(0.0f, 1.0f)};
    short_run.Start();
    CHECK(short_run.Advance(0.12f) == 3);

    EmissionRun negative_run;
    negative_run.system.rate_over_time = MakeConstant(-1.0f);
    negative_run.Start();
    CHECK(negative_run.Advance(1.05f) == 0);
    negative_run.system.rate_over_time = MakeConstant(10.0f);
    CHECK(negative_run.Advance(1.05f) == 10);
}

TEST_CASE("ParticleEmission: the largest rate stops at the sink")
{
    EmissionRun run;
    run.system.rate_over_time = MakeConstant(std::numeric_limits<float>::max());
    run.Start();
    int accepted = 0;
    for (int i = 0; i < 3; ++i)
    {
        run.emission.Advance(run.system, 2.0f, [&accepted](const SDEngine::Scene::ParticleSpawn& spawn) {
            CHECK(std::isfinite(spawn.age));
            return ++accepted % 10 != 0;
        });
    }
    CHECK(accepted > 0);
    CHECK(accepted <= 30);
}

TEST_CASE("ParticleEmission: the duration becomes shorter while playing")
{
    for (const bool looping : {true, false})
    {
        CAPTURE(looping);
        EmissionRun run;
        run.system.looping = looping;
        run.Start();
        REQUIRE(run.Advance(0.02f, 178) == 35);
        run.system.duration = 1.0f;
        CHECK(run.emission.GetCycleProgress(run.system) == 1.0f);
        const size_t count = run.Advance(0.02f);
        if (!looping)
        {
            CHECK(count == 35);
            CHECK(run.Advance(0.02f) == 35);
            CHECK(run.emission.GetCycleProgress(run.system) == 1.0f);
            CHECK_FALSE(run.emission.IsEmitting());
            continue;
        }
        REQUIRE(count == 41);
        CHECK(std::abs(run.emission.GetCycleProgress(run.system) - 0.58f) < 0.001f);
        const float expected[] = {0.0186f, 0.0152f, 0.0117f, 0.0083f, 0.0048f, 0.0014f};
        for (size_t i = 0; i < std::size(expected); ++i)
        {
            CAPTURE(i);
            CHECK(std::abs(run.spawns[35 + i].age - expected[i]) < 0.0002f);
        }
        CHECK(run.Advance(0.02f) == 41);
    }
}

TEST_CASE("ParticleEmission: a shorter duration that ends at the cycle start")
{
    EmissionRun run;
    run.system.rate_over_time = MakeConstant(0.0f);
    run.system.bursts = {MakeBurst(0.0f, 1.0f)};
    run.Start();
    REQUIRE(run.Advance(0.5f, 5) == 1);
    run.system.duration = 1.0f;
    // 時刻 2.5 から 0.5 秒進めると、余りの時刻がちょうど 0 になる。
    REQUIRE(run.Advance(0.5f) == 2);
    CHECK(run.spawns[1].age == 0.0f);
    CHECK(run.spawns[1].update_ratio == 1.0f);
}

TEST_CASE("ParticleEmission: a negative start delay is zero")
{
    EmissionRun run;
    run.system.start_delay = MakeConstant(-1.0f);
    run.Start();
    CHECK(run.Advance(0.02f) == 0);
    CHECK(run.Advance(0.1f) == 1);
}

TEST_CASE("ParticleEmission: rate over distance")
{
    constexpr float FRAME_SECONDS = 0.02f;
    EmissionRun run;
    run.system.rate_over_time = MakeConstant(0.0f);
    run.system.rate_over_distance = MakeConstant(2.0f);
    const auto check_ratios = [](const std::vector<SDEngine::Scene::ParticleSpawn>& spawns,
                                 const std::vector<float>& expected) {
        REQUIRE(spawns.size() == expected.size());
        for (size_t i = 0; i < expected.size(); ++i)
        {
            CHECK(std::abs(spawns[i].update_ratio - expected[i]) <= 0.001f);
        }
    };

    SUBCASE("an update of zero seconds")
    {
        run.Start();
        const auto spawns = run.AdvanceMoved(0.0f, 1.25f);
        check_ratios(spawns, {0.4f, 0.8f});
        for (const auto& spawn : spawns)
        {
            CHECK(spawn.age == 0.0f);
        }
    }
    SUBCASE("the distance during the start delay does not count")
    {
        run.system.start_delay = MakeConstant(0.5f);
        run.system.rate_over_distance = MakeConstant(4.0f);
        run.Start();
        check_ratios(run.AdvanceMoved(1.0f, 2.0f), {0.625f, 0.75f, 0.875f, 1.0f});
    }
    SUBCASE("the distance after the duration does not count")
    {
        run.system.looping = false;
        run.system.duration = 1.0f;
        run.Start();
        const auto spawns = run.AdvanceMoved(2.0f, 4.0f);
        check_ratios(spawns, {0.125f, 0.25f, 0.375f, 0.5f});
        CHECK(std::abs(spawns[0].age - 1.75f) <= 0.001f);
        CHECK(run.AdvanceMoved(2.0f, 4.0f).empty());
    }
    SUBCASE("a new rate applies only to the new distance")
    {
        run.Start();
        CHECK(run.AdvanceMoved(FRAME_SECONDS, 10.0f).size() == 20);
        run.system.rate_over_distance = MakeConstant(10.0f);
        CHECK(run.AdvanceMoved(FRAME_SECONDS, 0.25f).size() == 2);
    }
    SUBCASE("a disabled emission does not count the distance")
    {
        run.Start();
        run.system.emission_enabled = false;
        CHECK(run.AdvanceMoved(FRAME_SECONDS, 3.0f).empty());
        run.system.emission_enabled = true;
        CHECK(run.AdvanceMoved(FRAME_SECONDS, 0.25f).empty());
    }
    SUBCASE("restart clears the fraction")
    {
        run.Start();
        CHECK(run.AdvanceMoved(FRAME_SECONDS, 0.25f).empty());
        run.emission.Restart();
        CHECK(run.AdvanceMoved(FRAME_SECONDS, 0.25f).empty());
    }
    SUBCASE("nothing after the emission stops")
    {
        run.Start();
        run.emission.StopEmitting();
        CHECK(run.AdvanceMoved(FRAME_SECONDS, 3.0f).empty());
    }
}
