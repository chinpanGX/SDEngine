#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <random>
#include <vector>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "Common/RandomPoints.h"
#include "Core/Math.h"
#include "Scene/ParticleTestHelpers.h"
#include "Scene/Particles/ParticleNoise.h"
#include "Scene/Particles/ParticleRandom.h"

using SDEngine::Vector3;
using SDEngine::Scene::GetNoiseVelocity;
using SDEngine::Scene::GetParticleRatio;
using SDEngine::Scene::Particle;
using SDEngine::Scene::ParticleRandomItem;
using SDEngine::Scene::ParticleSystem;
using SDEngine::Tests::MakeConstant;
using SDEngine::Tests::MakeLine;
using SDEngine::Tests::MakeRandomPoint;
using SDEngine::Tests::MakeTwoConstants;
using SDEngine::Tests::SimulationRun;

namespace
{
    constexpr float STEP_SECONDS = 0.02f;
    constexpr float TOLERANCE = 0.001f;
    constexpr Vector3 START{0.5f, 1.0f, 1.5f};
    // START での、既定値のゆらぎの速度。倍精度の、別に書いた計算で求めた値。
    constexpr Vector3 START_VELOCITY{-0.46899f, -0.35490f, -0.01729f};

    [[nodiscard]] SimulationRun MakeRun()
    {
        SimulationRun run;
        run.system.shape_enabled = false;
        run.system.rate_over_time = MakeConstant(0.0f);
        run.system.start_speed = MakeConstant(0.0f);
        run.system.start_lifetime = MakeConstant(10.0f);
        run.system.noise_enabled = true;
        return run;
    }

    void EmitAt(SimulationRun& run, const Vector3& position, uint32_t count = 1)
    {
        run.step.emitter = SDEngine::MakeTranslation({position.x, position.y, position.z});
        run.step.previous_emitter = run.step.emitter;
        const size_t before = run.simulation.GetParticles().size();
        REQUIRE(run.Emit(count) == before + count);
    }

    [[nodiscard]] const Particle& First(const SimulationRun& run)
    {
        REQUIRE_FALSE(run.simulation.GetParticles().empty());
        return run.simulation.GetParticles().front();
    }

    [[nodiscard]] Vector3 Difference(const Vector3& a, const Vector3& b)
    {
        return {a.x - b.x, a.y - b.y, a.z - b.z};
    }

    [[nodiscard]] float LengthOf(const Vector3& value)
    {
        return SDEngine::Length({value.x, value.y, value.z});
    }

    void CheckNear(const Vector3& actual, const Vector3& expected, float tolerance = TOLERANCE)
    {
        CHECK(std::abs(actual.x - expected.x) <= tolerance);
        CHECK(std::abs(actual.y - expected.y) <= tolerance);
        CHECK(std::abs(actual.z - expected.z) <= tolerance);
    }

    // 0 と -0 も区別する。
    [[nodiscard]] bool HasSameBits(const Vector3& a, const Vector3& b)
    {
        using Bits = std::array<uint32_t, 3>;
        return std::bit_cast<Bits>(a) == std::bit_cast<Bits>(b);
    }

    [[nodiscard]] Vector3 Evaluate(const ParticleSystem& system, const Vector3& position, uint32_t system_seed = 1,
                                   uint32_t particle_seed = 1, float progress = 0.0f)
    {
        const Particle particle{.position = position, .lifetime = 10.0f, .seed = particle_seed};
        return GetNoiseVelocity(system, system_seed, particle, progress);
    }

    [[nodiscard]] ParticleSystem MakeNoiseSystem()
    {
        ParticleSystem system;
        system.noise_enabled = true;
        return system;
    }

    // ±50 の中の 1 万点に、粒を 1 つずつ置く。
    void StartWithTenThousand(SimulationRun& run)
    {
        constexpr int32_t COUNT = 10000;
        run.system.max_particles = COUNT;
        run.Start();
        std::mt19937 random(1);
        for (int32_t i = 0; i < COUNT; ++i)
        {
            EmitAt(run, MakeRandomPoint(random, 50.0));
        }
    }

    // 粒ごとの、動いた量。
    [[nodiscard]] std::vector<Vector3> AdvanceAndMeasure(SimulationRun& run, int32_t steps)
    {
        const std::vector<Particle> before = run.CopyParticles();
        REQUIRE(run.Advance(STEP_SECONDS, steps) == before.size());
        const auto after = run.simulation.GetParticles();
        std::vector<Vector3> moved;
        for (size_t i = 0; i < before.size(); ++i)
        {
            moved.push_back(Difference(after[i].position, before[i].position));
        }
        return moved;
    }
}

TEST_CASE("ParticleNoise: the same seed")
{
    const auto run_with_seed = [](uint32_t seed) {
        SimulationRun run = MakeRun();
        run.system.max_particles = 200;
        run.Start(seed);
        for (int32_t i = 1; i <= 100; ++i)
        {
            const float number = static_cast<float>(i);
            EmitAt(run, {0.37f * number, 0.53f * number, 0.71f * number}, 2);
        }
        std::array<std::vector<Particle>, 2> result;
        result[0] = run.CopyParticles();
        run.Advance(STEP_SECONDS, 50);
        result[1] = run.CopyParticles();
        return result;
    };
    const auto first = run_with_seed(1);
    const auto again = run_with_seed(1);
    const auto other = run_with_seed(2);
    REQUIRE(first[1].size() == 200);
    REQUIRE(again[1].size() == 200);
    REQUIRE(other[1].size() == 200);
    for (size_t i = 0; i < first[0].size(); ++i)
    {
        CAPTURE(i);
        CHECK(HasSameBits(first[0][i].position, other[0][i].position));
        CHECK(HasSameBits(first[1][i].position, again[1][i].position));
        CHECK_FALSE(HasSameBits(first[1][i].position, other[1][i].position));
        CHECK(HasSameBits(first[1][i].position, first[1][i ^ 1].position));
    }
}

TEST_CASE("ParticleNoise: only the system seed and the position")
{
    const ParticleSystem system = MakeNoiseSystem();
    const Vector3 value = Evaluate(system, START, 1, 1);
    CheckNear(value, START_VELOCITY);
    CHECK(HasSameBits(value, Evaluate(system, START, 1, 2)));

    constexpr Vector3 OTHER{21.0f, -6.5f, 8.25f};
    const Vector3 seven = Evaluate(system, OTHER, 7);
    CheckNear(seven, {-0.46550f, -0.35726f, -0.13304f});
    CHECK(LengthOf(Difference(seven, Evaluate(system, OTHER, 1))) > TOLERANCE);

    CHECK(Evaluate(ParticleSystem{}, START) == Vector3{});
}

TEST_CASE("ParticleNoise: values out of range")
{
    constexpr float INVALID = std::numeric_limits<float>::quiet_NaN();
    const auto with_octaves = [](int32_t octaves) {
        ParticleSystem system = MakeNoiseSystem();
        system.noise_octaves = octaves;
        return Evaluate(system, START);
    };
    CHECK(HasSameBits(with_octaves(0), with_octaves(1)));
    CHECK(HasSameBits(with_octaves(-1), with_octaves(1)));
    CHECK(HasSameBits(with_octaves(9), with_octaves(4)));
    CHECK_FALSE(HasSameBits(with_octaves(4), with_octaves(1)));

    const Vector3 expected = Evaluate(MakeNoiseSystem(), START);
    ParticleSystem frequency = MakeNoiseSystem();
    frequency.noise_frequency = INVALID;
    CHECK(HasSameBits(Evaluate(frequency, START), expected));
    ParticleSystem strength = MakeNoiseSystem();
    strength.noise_strength = MakeConstant(INVALID);
    CHECK(HasSameBits(Evaluate(strength, START), expected));

    const auto with_frequency = [](float value) {
        ParticleSystem system = MakeNoiseSystem();
        system.noise_frequency = value;
        return Evaluate(system, {2500.0f, 5000.0f, 7500.0f});
    };
    const Vector3 smallest = with_frequency(0.0001f);
    CheckNear(smallest, START_VELOCITY);
    CHECK(HasSameBits(with_frequency(0.0f), smallest));
    CHECK(HasSameBits(with_frequency(-1.0f), smallest));
}

TEST_CASE("ParticleNoise: curves use the start of the step")
{
    SimulationRun run = MakeRun();
    run.system.start_lifetime = MakeConstant(1.0f);
    run.system.noise_strength = MakeLine(1.0f);
    run.Start();
    EmitAt(run, START);
    run.Advance(0.1f);
    CHECK(HasSameBits(First(run).position, START));
    run.Advance(0.1f);
    CheckNear(Difference(First(run).position, START), {-0.0046899f, -0.0035490f, -0.0001729f}, 0.00001f);
}

TEST_CASE("ParticleNoise: zero strength")
{
    const auto make = [](bool is_enabled) {
        SimulationRun run = MakeRun();
        run.system.start_speed = MakeConstant(5.0f);
        run.system.gravity_modifier = MakeConstant(1.0f);
        run.system.noise_enabled = is_enabled;
        run.system.noise_strength = MakeConstant(0.0f);
        run.step.gravity = {0.0f, -9.81f, 0.0f};
        run.Start();
        EmitAt(run, START);
        return run;
    };
    SimulationRun zero = make(true);
    SimulationRun off = make(false);
    for (int32_t i = 0; i < 50; ++i)
    {
        zero.Advance(STEP_SECONDS);
        off.Advance(STEP_SECONDS);
        CAPTURE(i);
        CHECK(HasSameBits(First(zero).position, First(off).position));
        CHECK(HasSameBits(First(zero).velocity, First(off).velocity));
    }
}

TEST_CASE("ParticleNoise: twice the strength")
{
    const auto measure = [](float strength) {
        SimulationRun run = MakeRun();
        run.system.noise_strength = MakeConstant(strength);
        StartWithTenThousand(run);
        const std::vector<Vector3> moved = AdvanceAndMeasure(run, 50);
        double sum = 0.0;
        for (const Vector3& value : moved)
        {
            sum += LengthOf(value);
        }
        return sum / static_cast<double>(moved.size());
    };
    const double one = measure(1.0f);
    const double two = measure(2.0f);
    CAPTURE(one);
    CAPTURE(two);
    CHECK(std::abs(one - 1.607) <= 0.08);
    CHECK(std::abs(two - 2.461) <= 0.08);
    CHECK(two > one);
}

TEST_CASE("ParticleNoise: damping and frequency")
{
    struct DampingCase
    {
        float frequency;
        bool has_damping;
        double expected;
    };
    for (const DampingCase& value :
         {DampingCase{0.5f, true, 1.2532}, {1.0f, true, 1.2532}, {0.5f, false, 0.627}, {1.0f, false, 1.253}})
    {
        SimulationRun run = MakeRun();
        run.system.noise_frequency = value.frequency;
        run.system.noise_damping = value.has_damping;
        StartWithTenThousand(run);
        const std::vector<Vector3> moved = AdvanceAndMeasure(run, 1);
        double square = 0.0;
        for (const Vector3& item : moved)
        {
            square += static_cast<double>(item.x) * item.x + static_cast<double>(item.y) * item.y +
                      static_cast<double>(item.z) * item.z;
        }
        const double actual = std::sqrt(square / (3.0 * static_cast<double>(moved.size()))) / STEP_SECONDS;
        CAPTURE(value.frequency);
        CAPTURE(value.has_damping);
        CAPTURE(actual);
        CHECK(std::abs(actual - value.expected) <= 0.03);
    }
}

TEST_CASE("ParticleNoise: not in the velocity")
{
    SimulationRun run = MakeRun();
    run.Start();
    EmitAt(run, START);
    for (int32_t i = 0; i < 50; ++i)
    {
        run.Advance(STEP_SECONDS);
        CHECK(First(run).velocity == Vector3{});
    }
    CheckNear(Difference(First(run).position, START), {-0.26727f, -0.17386f, 0.52018f});
}

TEST_CASE("ParticleNoise: the limit")
{
    SimulationRun run = MakeRun();
    run.system.limit_velocity_over_lifetime_enabled = true;
    run.system.limit_velocity_speed = MakeConstant(0.1f);
    run.system.limit_velocity_dampen = 1.0f;
    run.Start();
    EmitAt(run, START);
    run.Advance(STEP_SECONDS);
    CHECK(std::abs(LengthOf(Difference(First(run).position, START)) - 0.002f) <= 0.00001f);
}

TEST_CASE("ParticleNoise: a random strength")
{
    ParticleSystem system = MakeNoiseSystem();
    system.noise_strength = MakeTwoConstants(0.0f, 2.0f);
    const Vector3 one = Evaluate(MakeNoiseSystem(), START);
    REQUIRE(one.x != 0.0f);
    REQUIRE(one.y != 0.0f);
    REQUIRE(one.z != 0.0f);
    float min = std::numeric_limits<float>::max();
    float max = 0.0f;
    for (uint32_t seed = 1; seed <= 100; ++seed)
    {
        CAPTURE(seed);
        const Vector3 value = Evaluate(system, START, 1, seed);
        const float expected = 2.0f * GetParticleRatio(seed, ParticleRandomItem::NoiseStrength);
        CheckNear({value.x / one.x, value.y / one.y, value.z / one.z}, {expected, expected, expected}, 0.0001f);
        min = std::min(min, value.x / one.x);
        max = std::max(max, value.x / one.x);
        CHECK(HasSameBits(Evaluate(system, START, 1, seed, 0.5f), value));
        CHECK(HasSameBits(Evaluate(system, START, 1, seed, 0.9f), value));
    }
    CHECK(min < 0.1f);
    CHECK(max > 1.9f);
}

TEST_CASE("ParticleNoise: a steady state does not allocate")
{
    SimulationRun run = MakeRun();
    run.system.noise_octaves = 4;
    run.system.max_particles = 1000;
    run.Start();
    EmitAt(run, START, 1000);
    run.Advance(STEP_SECONDS, 60);
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    const size_t count = run.Advance(STEP_SECONDS, 100);
    const uint64_t after = SDEngine::Tests::GetThreadAllocationCount();
    CHECK(after - before == 0);
    CHECK(count == 1000);
}
