#include <algorithm>
#include <chrono>
#include <cmath>
#include <iterator>
#include <limits>
#include <set>
#include <string_view>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "Core/SrgbConversion.h"
#include "Scene/ParticleTestHelpers.h"
#include "Scene/Particles/ParticleLimits.h"
#include "Scene/Particles/ParticleRandom.h"

using SDEngine::Color;
using SDEngine::LinearToSrgb;
using SDEngine::MinMaxCurve;
using SDEngine::MinMaxCurveMode;
using SDEngine::MinMaxGradient;
using SDEngine::MinMaxGradientMode;
using SDEngine::SrgbToLinear;
using SDEngine::Scene::GetParticleColor;
using SDEngine::Scene::GetParticleRatio;
using SDEngine::Scene::GetParticleSize;
using SDEngine::Scene::GetPrewarmSeconds;
using SDEngine::Scene::Particle;
using SDEngine::Scene::ParticleRandomItem;
using SDEngine::Scene::ParticleSystem;
using SDEngine::Tests::MakeBurst;
using SDEngine::Tests::MakeConstant;
using SDEngine::Tests::MakeLine;
using SDEngine::Tests::MakeTwoConstants;
using SDEngine::Tests::SimulationRun;

namespace
{
    constexpr float GRAVITY = -9.81f;

    struct PrewarmCase
    {
        float duration;
        float lifetime;
        float seconds;
        int count;
        float rate = 10.0f;
        float delay = 0.0f;
        bool looping = true;
    };

    constexpr PrewarmCase PREWARM_CASES[] = {
        {5.0f, 5.0f, 5.0f, 49},
        {5.0f, 5.0f, 5.0f, 45, 10.0f, 0.5f},
        {5.0f, 5.0f, 5.0f, 49, 10.0f, 0.0f, false},
        {1.0f, 5.0f, 5.0f, 49},
        {2.0f, 5.0f, 6.0f, 49},
        {3.0f, 5.0f, 6.0f, 49},
        {4.0f, 1.0f, 4.0f, 9},
        {1.0f, 1.0f, 1.0f, 9},
        {1.0f, 2.5f, 3.0f, 24},
        {0.5f, 3.2f, 3.5f, 32},
        {5.0f, 2.0f, 5.0f, 19},
        {5.0f, 7.0f, 10.0f, 69},
        {2.0f, 3.0f, 4.0f, 299, 100.0f},
        {7.0f, 3.0f, 7.0f, 299, 100.0f},
        {5.0f, 5.0f, 5.0f, 499, 100.0f},
        {1.0f, 5.0f, 5.0f, 499, 100.0f},
    };

    [[nodiscard]] ParticleSystem MakePrewarmSystem(const PrewarmCase& value)
    {
        ParticleSystem system;
        system.shape_enabled = false;
        system.prewarm = true;
        system.duration = value.duration;
        system.looping = value.looping;
        system.start_lifetime = MakeConstant(value.lifetime);
        system.start_delay = MakeConstant(value.delay);
        system.rate_over_time = MakeConstant(value.rate);
        return system;
    }

    // どの粒も、位置 0 から +Z へ出す。
    [[nodiscard]] SimulationRun MakePointRun()
    {
        SimulationRun run;
        run.system.shape_enabled = false;
        return run;
    }

    // Rate では出さず、Burst だけで出す。初速は 0。
    [[nodiscard]] SimulationRun MakeBurstRun(std::vector<SDEngine::Scene::ParticleBurst> bursts, float lifetime)
    {
        SimulationRun run = MakePointRun();
        run.system.rate_over_time = MakeConstant(0.0f);
        run.system.start_speed = MakeConstant(0.0f);
        run.system.start_lifetime = MakeConstant(lifetime);
        run.system.bursts = std::move(bursts);
        run.step.gravity = {0.0f, GRAVITY, 0.0f};
        return run;
    }

    [[nodiscard]] MinMaxGradient MakeColorGradient(const Color& from, const Color& to)
    {
        return {.min_max_state = MinMaxGradientMode::Gradient,
                .max_gradient = {.color_keys = {{.time = 0.0f, .color = from}, {.time = 1.0f, .color = to}},
                                 .alpha_keys = {{.time = 0.0f, .alpha = from.a}, {.time = 1.0f, .alpha = to.a}}}};
    }

    [[nodiscard]] Color MakeSrgbColor(float r, float g, float b, float a)
    {
        return {SrgbToLinear(r), SrgbToLinear(g), SrgbToLinear(b), a};
    }

    void CheckSrgbColor(const Color& color, float r, float g, float b, float a)
    {
        constexpr float TOLERANCE = 1.0f / 255.0f;
        CHECK(std::abs(LinearToSrgb(color.r) - r / 255.0f) <= TOLERANCE);
        CHECK(std::abs(LinearToSrgb(color.g) - g / 255.0f) <= TOLERANCE);
        CHECK(std::abs(LinearToSrgb(color.b) - b / 255.0f) <= TOLERANCE);
        CHECK(std::abs(color.a - a) <= TOLERANCE);
    }

    void CheckSameFiniteParticles(const SimulationRun& a, const SimulationRun& b)
    {
        const auto left = a.simulation.GetParticles();
        const auto right = b.simulation.GetParticles();
        REQUIRE(!left.empty());
        REQUIRE(left.size() == right.size());
        for (size_t i = 0; i < left.size(); ++i)
        {
            CAPTURE(i);
            CHECK(left[i].position == right[i].position);
            CHECK(left[i].velocity == right[i].velocity);
            CHECK(left[i].lifetime == right[i].lifetime);
            CHECK(left[i].rotation == right[i].rotation);
            const float size = GetParticleSize(a.system, left[i]);
            CHECK(size == GetParticleSize(b.system, right[i]));
            for (const float value : {left[i].position.x, left[i].position.y, left[i].position.z, left[i].velocity.x,
                                      left[i].velocity.y, left[i].velocity.z, left[i].lifetime, left[i].rotation, size})
            {
                CHECK(std::isfinite(value));
            }
        }
    }
}

TEST_CASE("ParticleSimulation: the count settles")
{
    SimulationRun run = MakePointRun();
    run.Start();
    run.Advance(0.02f, 500);
    size_t max = 0;
    size_t min = SIZE_MAX;
    for (int i = 0; i < 500; ++i)
    {
        const size_t count = run.Advance(0.02f);
        max = std::max(max, count);
        min = std::min(min, count);
    }
    CHECK(min >= 49);
    CHECK(max == 50);
}

TEST_CASE("ParticleSimulation: the maximum keeps the oldest")
{
    SimulationRun run = MakePointRun();
    run.system.max_particles = 20;
    run.Start();
    REQUIRE(run.Advance(0.02f, 200) == 20);
    const auto particles = run.simulation.GetParticles();
    for (size_t i = 0; i < particles.size(); ++i)
    {
        CAPTURE(i);
        CHECK(std::abs(particles[i].age - (3.9f - 0.1f * static_cast<float>(i))) < 0.001f);
    }
}

TEST_CASE("ParticleSimulation: the maximum changes while playing")
{
    SimulationRun run = MakePointRun();
    run.system.start_lifetime = MakeConstant(10.0f);
    run.system.max_particles = 20;
    run.Start();
    REQUIRE(run.Advance(0.02f, 150) == 20);
    const auto before = run.CopyParticles();
    run.system.max_particles = 30;
    REQUIRE(run.Advance(0.02f, 100) == 30);
    run.system.max_particles = 10;
    REQUIRE(run.Advance(0.02f, 50) == 30);
    REQUIRE(run.Emit(5) == 30);
    const auto after = run.simulation.GetParticles();
    for (size_t i = 0; i < before.size(); ++i)
    {
        CAPTURE(i);
        CHECK(after[i].seed == before[i].seed);
    }
}

TEST_CASE("ParticleSimulation: a particle that dies within the update")
{
    SimulationRun run = MakePointRun();
    run.system.start_lifetime = MakeConstant(0.25f);
    run.system.max_particles = 3;
    run.Start();
    REQUIRE(run.Advance(1.0f) == 3);
    const auto particles = run.simulation.GetParticles();
    CHECK(std::abs(particles[0].age - 0.2f) < 0.001f);
    CHECK(std::abs(particles[1].age - 0.1f) < 0.001f);
    CHECK(std::abs(particles[2].age) < 0.001f);
}

TEST_CASE("ParticleSimulation: not looping stops at the duration")
{
    SimulationRun run = MakePointRun();
    run.system.looping = false;
    run.system.duration = 1.0f;
    run.system.start_lifetime = MakeConstant(2.0f);
    run.Start();
    CHECK(run.Advance(0.02f, 50) == 9);
    CHECK(run.Advance(0.02f) == 9);
    CHECK_FALSE(run.simulation.IsEmitting());
    for (int i = 0; i < 100; ++i)
    {
        CHECK(run.Advance(0.02f) <= 9);
    }
    CHECK(run.Advance(0.02f) == 0);

    run.Start();
    CHECK(run.simulation.IsEmitting());
    CHECK(run.Advance(1.0f) == 9);
    CHECK_FALSE(run.simulation.IsEmitting());
}

TEST_CASE("ParticleSimulation: not looping with a zero rate")
{
    SimulationRun burst = MakeBurstRun({MakeBurst(0.5f, 5.0f)}, 5.0f);
    burst.system.looping = false;
    burst.system.duration = 1.0f;
    burst.Start();
    CHECK(burst.Advance(0.02f, 100) == 5);
    CHECK_FALSE(burst.simulation.IsEmitting());
    burst.Start();
    CHECK(burst.Advance(2.0f) == 5);
    CHECK_FALSE(burst.simulation.IsEmitting());

    SimulationRun rate = MakePointRun();
    rate.system.looping = false;
    rate.system.duration = 1.0f;
    rate.Start();
    CHECK(rate.Advance(0.5f) == 5);
    rate.system.rate_over_time = MakeConstant(0.0f);
    CHECK(rate.Advance(0.02f, 50) == 5);
    CHECK_FALSE(rate.simulation.IsEmitting());
}

TEST_CASE("ParticleSimulation: restart waits for the start delay again")
{
    SimulationRun run = MakePointRun();
    run.system.start_delay = MakeConstant(0.5f);
    run.Start();
    const size_t first = run.Advance(0.02f, 50);
    CHECK(first >= 4);
    CHECK(first <= 5);
    run.simulation.StopEmitting();
    run.simulation.Restart();
    CHECK(run.Advance(0.02f, 23) == first);
    const size_t last = run.Advance(0.02f, 27);
    CHECK(last >= first + 4);
    CHECK(last <= first + 5);
}

TEST_CASE("ParticleSimulation: a zero lifetime is clamped")
{
    SimulationRun run = MakeBurstRun({}, 0.0f);
    run.Start();
    REQUIRE(run.Emit(1) == 1);
    CHECK(run.simulation.GetParticles()[0].lifetime == 0.0001f);
    CHECK(run.Advance(0.02f) == 0);
}

TEST_CASE("ParticleSimulation: invalid numbers use the default")
{
    using namespace SDEngine::Scene;
    const auto make = [](bool is_nan) {
        const auto pick = [is_nan](const ParticleLimit& limit) {
            return is_nan ? std::numeric_limits<float>::quiet_NaN() : limit.default_value;
        };
        SimulationRun run = MakePointRun();
        run.system.duration = pick(PARTICLE_DURATION);
        run.system.start_delay = MakeConstant(pick(PARTICLE_START_DELAY));
        run.system.start_lifetime = MakeConstant(pick(PARTICLE_START_LIFETIME));
        run.system.start_speed = MakeConstant(pick(PARTICLE_START_SPEED));
        run.system.start_size = MakeConstant(pick(PARTICLE_START_SIZE));
        run.system.start_rotation = MakeConstant(pick(PARTICLE_START_ROTATION));
        run.system.rate_over_time = MakeConstant(pick(PARTICLE_RATE_OVER_TIME));
        run.system.gravity_modifier = MakeConstant(pick(PARTICLE_GRAVITY_MODIFIER));
        run.system.size_over_lifetime_enabled = true;
        run.system.size_over_lifetime = MakeConstant(pick(PARTICLE_SIZE_OVER_LIFETIME));
        run.system.rotation_over_lifetime_enabled = true;
        run.system.rotation_over_lifetime = MakeConstant(pick(PARTICLE_ROTATION_OVER_LIFETIME));
        run.step.gravity = {0.0f, GRAVITY, 0.0f};
        run.Start();
        run.Advance(0.02f, 50);
        return run;
    };
    CheckSameFiniteParticles(make(true), make(false));

    const auto make_gravity = [](float modifier) {
        SimulationRun run = MakePointRun();
        run.system.gravity_modifier = MakeConstant(modifier);
        run.step.gravity = {0.0f, GRAVITY, 0.0f};
        run.Start();
        run.Advance(0.02f, 50);
        return run;
    };
    CheckSameFiniteParticles(make_gravity(std::numeric_limits<float>::quiet_NaN()),
                             make_gravity(PARTICLE_GRAVITY_MODIFIER.default_value));
}

TEST_CASE("ParticleSimulation: speed is applied by the caller")
{
    SimulationRun fast = MakePointRun();
    fast.system.simulation_speed = 2.0f;
    SimulationRun normal = MakePointRun();
    fast.Start();
    normal.Start();
    const size_t count = fast.Advance(0.04f, 50);
    normal.Advance(0.04f, 50);
    CHECK(count >= 19);
    CHECK(count <= 20);
    CheckSameFiniteParticles(fast, normal);
}

TEST_CASE("ParticleSimulation: stop, restart, clear and emit")
{
    SimulationRun run = MakePointRun();
    run.system.bursts = {MakeBurst(0.5f, 5.0f)};
    run.Start();
    CHECK(run.Advance(0.02f, 50) == 14);
    run.simulation.StopEmitting();
    CHECK_FALSE(run.simulation.IsEmitting());
    CHECK(run.Advance(0.02f, 50) == 14);
    CHECK(run.Emit(3) == 17);
    CHECK_FALSE(run.simulation.IsEmitting());
    run.simulation.Restart();
    CHECK(run.simulation.IsEmitting());
    CHECK(run.Advance(0.02f, 50) == 31);
    std::set<uint32_t> seeds;
    for (const Particle& particle : run.simulation.GetParticles())
    {
        seeds.insert(particle.seed);
    }
    CHECK(seeds.size() == 31);
    run.simulation.Clear();
    CHECK(run.simulation.GetParticles().empty());
    CHECK(run.simulation.IsEmitting());
    CHECK(run.Advance(0.02f, 50) == 10);
}

TEST_CASE("ParticleSimulation: emission disabled")
{
    SimulationRun run = MakePointRun();
    run.system.emission_enabled = false;
    run.system.max_particles = 20;
    run.system.bursts = {MakeBurst(0.5f, 5.0f)};
    run.Start();
    CHECK(run.Advance(0.02f, 50) == 0);
    CHECK(run.Emit(30) == 20);
    CHECK(run.simulation.IsEmitting());
}

TEST_CASE("ParticleSimulation: prewarm length")
{
    for (const PrewarmCase& value : PREWARM_CASES)
    {
        CAPTURE(value.duration);
        CAPTURE(value.lifetime);
        CHECK(std::abs(GetPrewarmSeconds(MakePrewarmSystem(value)) - value.seconds) < 0.0001f);
    }

    const auto measure = [](float duration, const MinMaxCurve& lifetime) {
        ParticleSystem system;
        system.duration = duration;
        system.start_lifetime = lifetime;
        return GetPrewarmSeconds(system);
    };
    CHECK(std::abs(measure(1.0f, MakeTwoConstants(1.0f, 5.0f)) - 5.0f) < 0.0001f);
    CHECK(std::abs(measure(3.0f, MakeTwoConstants(1.0f, 5.0f)) - 6.0f) < 0.0001f);
    CHECK(std::abs(measure(1.0f, MakeTwoConstants(2.2f, 3.7f)) - 4.0f) < 0.0001f);
    CHECK(std::abs(measure(3.0f, MakeTwoConstants(2.2f, 3.7f)) - 6.0f) < 0.0001f);
    CHECK(std::abs(measure(0.2f, MakeConstant(0.6f)) - 0.6f) < 0.0001f);
    CHECK(std::abs(measure(5.0f, MakeConstant(0.0001f)) - 5.0f) < 0.0001f);
}

TEST_CASE("ParticleSimulation: prewarm length with a curve")
{
    // 点の値は 0.5 で、真ん中だけが 1.0 になる。
    const SDEngine::Curve arch{.keys = {{.time = 0.0f, .value = 0.5f, .in_slope = 0.0f, .out_slope = 2.0f},
                                        {.time = 1.0f, .value = 0.5f, .in_slope = -2.0f, .out_slope = 0.0f}}};
    ParticleSystem system;
    system.duration = 1.0f;
    system.start_lifetime = {.min_max_state = MinMaxCurveMode::Curve, .scalar = 4.8f, .max_curve = arch};
    CHECK(std::abs(GetPrewarmSeconds(system) - 5.0f) < 0.0001f);
    system.duration = 3.0f;
    CHECK(std::abs(GetPrewarmSeconds(system) - 6.0f) < 0.0001f);

    system.duration = 1.0f;
    system.start_lifetime.min_max_state = MinMaxCurveMode::TwoCurves;
    system.start_lifetime.min_curve = arch;
    system.start_lifetime.max_curve = {.keys = {{.time = 0.0f, .value = 0.5f}, {.time = 1.0f, .value = 0.5f}}};
    CHECK(std::abs(GetPrewarmSeconds(system) - 5.0f) < 0.0001f);
}

TEST_CASE("ParticleSimulation: prewarm count")
{
    for (const PrewarmCase& value : PREWARM_CASES)
    {
        CAPTURE(value.duration);
        CAPTURE(value.lifetime);
        CAPTURE(value.rate);
        SimulationRun run = MakePointRun();
        run.system = MakePrewarmSystem(value);
        run.Start();
        const int count = static_cast<int>(run.simulation.GetParticles().size());
        CAPTURE(count);
        CHECK(std::abs(count - value.count) <= 1);
    }
}

TEST_CASE("ParticleSimulation: prewarm ages")
{
    for (const PrewarmCase& value : PREWARM_CASES)
    {
        CAPTURE(value.duration);
        CAPTURE(value.lifetime);
        CAPTURE(value.rate);
        SimulationRun run = MakePointRun();
        run.system = MakePrewarmSystem(value);
        run.Start();
        const auto particles = run.simulation.GetParticles();
        REQUIRE(!particles.empty());
        const float oldest = particles[0].age;
        CAPTURE(oldest);
        if (value.delay > 0.0f)
        {
            CHECK(std::abs(oldest - 4.4f) < 0.1f);
            continue;
        }
        const float interval = 1.0f / value.rate;
        CHECK(std::abs(oldest - (value.lifetime - interval)) <= interval);
        float max_error = 0.0f;
        for (size_t i = 1; i < particles.size(); ++i)
        {
            max_error = std::max(max_error, std::abs(particles[i - 1].age - particles[i].age - interval));
        }
        CHECK(max_error < 0.001f);
    }
}

TEST_CASE("ParticleSimulation: prewarm with a remainder")
{
    SimulationRun run = MakeBurstRun({MakeBurst(0.03f, 1.0f)}, 0.07f);
    run.system.prewarm = true;
    run.system.duration = 0.07f;
    run.system.gravity_modifier = MakeConstant(1.0f);
    run.Start();
    const auto particles = run.simulation.GetParticles();
    REQUIRE(particles.size() == 1);
    CHECK(std::abs(particles[0].age - 0.04f) < 0.0001f);
    CHECK(std::abs(particles[0].position.y + 0.010791f) < 0.00005f);
}

TEST_CASE("ParticleSimulation: prewarm applies gravity")
{
    SimulationRun run = MakePointRun();
    run.system.prewarm = true;
    run.system.start_speed = MakeConstant(0.0f);
    run.system.gravity_modifier = MakeConstant(1.0f);
    run.step.gravity = {0.0f, GRAVITY, 0.0f};
    run.Start();
    const auto particles = run.simulation.GetParticles();
    const auto particle =
        std::ranges::find_if(particles, [](const Particle& value) { return std::abs(value.age - 4.9f) < 0.001f; });
    REQUIRE(particle != particles.end());
    CHECK(std::abs(particle->velocity.y + 48.069f) < 0.01f);
}

TEST_CASE("ParticleSimulation: the emitter matrix and scales")
{
    const float half = std::sqrt(0.5f);
    SimulationRun run = MakePointRun();
    run.system.gravity_modifier = MakeConstant(1.0f);
    run.step.gravity = {0.0f, GRAVITY, 0.0f};
    run.step.emitter = SDEngine::Multiply(SDEngine::MakeRotation({0.0f, half, 0.0f, half}),
                                          SDEngine::MakeTranslation({10.0f, 20.0f, 30.0f}));
    run.step.previous_emitter = run.step.emitter;
    run.step.velocity_scale = {1.0f, 1.0f, 2.0f};
    run.step.position_scale = {2.0f, 2.0f, 2.0f};
    const auto check = [](const SDEngine::Vector3& actual, const SDEngine::Vector3& expected, float tolerance) {
        CHECK(std::abs(actual.x - expected.x) < tolerance);
        CHECK(std::abs(actual.y - expected.y) < tolerance);
        CHECK(std::abs(actual.z - expected.z) < tolerance);
    };

    run.Start();
    REQUIRE(run.Advance(0.15f) == 1);
    check(run.simulation.GetParticles()[0].position, {10.5f, 19.9755f, 30.0f}, 0.001f);
    check(run.simulation.GetParticles()[0].velocity, {10.0f, -0.4905f, 0.0f}, 0.001f);
    REQUIRE(run.Emit(1) == 2);
    check(run.simulation.GetParticles()[1].position, {10.0f, 20.0f, 30.0f}, 0.001f);
    check(run.simulation.GetParticles()[1].velocity, {10.0f, 0.0f, 0.0f}, 0.001f);

    run.system.prewarm = true;
    run.system.duration = 1.0f;
    run.system.start_lifetime = MakeConstant(1.0f);
    run.Start();
    REQUIRE(!run.simulation.GetParticles().empty());
    for (const Particle& particle : run.simulation.GetParticles())
    {
        CAPTURE(particle.age);
        CHECK(std::abs(particle.position.x - (10.0f + 10.0f * particle.age)) < 0.001f);
        CHECK(std::abs(particle.position.z - 30.0f) < 0.001f);
        CHECK(std::abs(particle.velocity.y - GRAVITY * particle.age) < 0.01f);
    }
}

TEST_CASE("ParticleSimulation: gravity")
{
    SimulationRun run = MakeBurstRun({MakeBurst(0.0f, 1.0f)}, 5.0f);
    run.system.gravity_modifier = MakeConstant(1.0f);
    run.Start();
    REQUIRE(run.Advance(0.02f, 50) == 1);
    CHECK(std::abs(run.simulation.GetParticles()[0].position.y + 5.0031f) < 0.001f);
    CHECK(std::abs(run.simulation.GetParticles()[0].velocity.y + 9.81f) < 0.001f);
}

TEST_CASE("ParticleSimulation: a gravity modifier curve")
{
    SimulationRun run = MakeBurstRun({MakeBurst(0.0f, 1.0f), MakeBurst(2.0f, 1.0f)}, 10.0f);
    run.system.duration = 4.0f;
    run.system.gravity_modifier = MakeLine(1.0f);
    run.Start();
    const auto measure = [&run](int count) {
        const auto before = run.CopyParticles();
        run.Advance(0.02f, count);
        const auto after = run.simulation.GetParticles();
        return std::pair{before[0].velocity.y - after[0].velocity.y, before[1].velocity.y - after[1].velocity.y};
    };
    REQUIRE(run.Advance(0.02f, 105) == 2);
    const auto [first, second] = measure(25);
    CHECK(std::abs(first - second) < 0.0001f);
    CHECK(std::abs(first - 2.88f) < 0.03f);
    CHECK(std::abs(second - 2.88f) < 0.03f);

    REQUIRE(run.Advance(0.02f, 75) >= 2);
    const auto [next_first, next_second] = measure(25);
    CHECK(std::abs(next_first - 0.43f) < 0.03f);
    CHECK(std::abs(next_second - 0.43f) < 0.03f);
}

TEST_CASE("ParticleSimulation: the cycle progress stays at the end")
{
    SimulationRun run = MakeBurstRun({MakeBurst(0.0f, 1.0f)}, 5.0f);
    run.system.looping = false;
    run.system.duration = 1.0f;
    run.system.gravity_modifier = MakeLine(1.0f);
    run.system.start_size = MakeLine(1.0f);
    run.Start();
    REQUIRE(run.Advance(0.02f, 55) == 1);
    const float before = run.simulation.GetParticles()[0].velocity.y;
    REQUIRE(run.Advance(0.02f, 50) == 1);
    CHECK(std::abs(before - run.simulation.GetParticles()[0].velocity.y - 9.81f) < 0.001f);
    REQUIRE(run.Emit(1) == 2);
    CHECK(std::abs(run.simulation.GetParticles()[1].start_size - 1.0f) < 0.001f);
    CHECK_FALSE(run.simulation.IsEmitting());
}

TEST_CASE("ParticleSimulation: a random gravity modifier")
{
    SimulationRun run = MakeBurstRun({MakeBurst(0.0f, 10.0f)}, 10.0f);
    run.system.gravity_modifier = MakeTwoConstants(0.0f, 2.0f);
    run.Start();
    REQUIRE(run.Advance(0.02f, 50) == 10);
    const auto first = run.CopyParticles();
    run.Advance(0.02f, 50);
    const auto second = run.CopyParticles();
    run.Advance(0.02f, 50);
    const auto third = run.CopyParticles();
    float min = std::numeric_limits<float>::max();
    float max = std::numeric_limits<float>::lowest();
    for (size_t i = 0; i < first.size(); ++i)
    {
        CAPTURE(i);
        const float speed = first[i].velocity.y;
        CHECK(std::abs(second[i].velocity.y - first[i].velocity.y - speed) < 0.001f);
        CHECK(std::abs(third[i].velocity.y - second[i].velocity.y - speed) < 0.001f);
        min = std::min(min, speed);
        max = std::max(max, speed);
    }
    CHECK(max - min > 1.0f);
}

TEST_CASE("ParticleSimulation: the seed decides the motion")
{
    const auto simulate = [](uint32_t seed) {
        SimulationRun run = MakePointRun();
        run.system.start_speed = MakeTwoConstants(1.0f, 3.0f);
        run.Start(seed);
        run.Advance(0.02f, 150);
        return run.CopyParticles();
    };
    const auto first = simulate(1);
    const auto same = simulate(1);
    const auto other = simulate(2);
    REQUIRE(!first.empty());
    REQUIRE(first.size() == same.size());
    REQUIRE(first.size() == other.size());
    CHECK(std::ranges::equal(first, same, {}, &Particle::position, &Particle::position));
    CHECK_FALSE(std::ranges::equal(first, other, {}, &Particle::position, &Particle::position));
}

TEST_CASE("ParticleSimulation: size and rotation over lifetime")
{
    const auto measure_size = [](float start_size, bool is_enabled) {
        SimulationRun run = MakeBurstRun({MakeBurst(0.0f, 1.0f)}, 2.0f);
        run.system.start_size = MakeConstant(start_size);
        run.system.size_over_lifetime_enabled = is_enabled;
        run.system.size_over_lifetime = MakeLine(1.0f);
        run.Start();
        REQUIRE(run.Advance(0.02f, 50) == 1);
        return GetParticleSize(run.system, run.simulation.GetParticles()[0]);
    };
    CHECK(std::abs(measure_size(1.0f, true) - 0.5f) < 0.001f);
    CHECK(std::abs(measure_size(2.0f, true) - 1.0f) < 0.001f);
    CHECK(std::abs(measure_size(2.0f, false) - 2.0f) < 0.001f);

    SimulationRun run = MakeBurstRun({MakeBurst(0.0f, 1.0f)}, 2.0f);
    run.system.rotation_over_lifetime_enabled = true;
    run.system.rotation_over_lifetime = MakeConstant(45.0f);
    run.Start();
    REQUIRE(run.Advance(0.02f, 50) == 1);
    CHECK(std::abs(run.simulation.GetParticles()[0].rotation - 45.0f) < 0.01f);
}

TEST_CASE("ParticleSimulation: a rotation curve and a random rotation")
{
    SimulationRun curve = MakeBurstRun({MakeBurst(0.0f, 1.0f)}, 2.0f);
    curve.system.rotation_over_lifetime_enabled = true;
    curve.system.rotation_over_lifetime = MakeLine(90.0f);
    curve.Start();
    REQUIRE(curve.Advance(0.02f, 50) == 1);
    CHECK(std::abs(curve.simulation.GetParticles()[0].rotation - 22.95f) < 0.01f);

    SimulationRun random = MakeBurstRun({MakeBurst(0.0f, 10.0f)}, 2.0f);
    random.system.rotation_over_lifetime_enabled = true;
    random.system.rotation_over_lifetime = MakeTwoConstants(0.0f, 90.0f);
    random.Start();
    REQUIRE(random.Advance(0.02f, 50) == 10);
    for (const Particle& particle : random.simulation.GetParticles())
    {
        const float expected = 90.0f * GetParticleRatio(particle.seed, ParticleRandomItem::RotationOverLifetime);
        CHECK(std::abs(particle.rotation - expected) < 0.01f);
    }
}

TEST_CASE("ParticleSimulation: color over lifetime")
{
    SimulationRun run = MakeBurstRun({MakeBurst(0.0f, 1.0f)}, 2.0f);
    run.system.start_color.max_color = {1.0f, 1.0f, 0.0f, 0.5f};
    run.system.color_over_lifetime = MakeColorGradient({1.0f, 1.0f, 1.0f, 1.0f}, {1.0f, 0.0f, 0.0f, 0.0f});
    run.system.color_over_lifetime_enabled = true;
    run.Start();
    REQUIRE(run.Advance(0.02f, 50) == 1);
    const Particle& particle = run.simulation.GetParticles()[0];
    CheckSrgbColor(GetParticleColor(run.system, particle), 255.0f, 127.0f, 0.0f, 0.25f);
    run.system.color_over_lifetime_enabled = false;
    CHECK(GetParticleColor(run.system, particle) == run.system.start_color.max_color);
}

TEST_CASE("ParticleSimulation: colors are multiplied in sRGB")
{
    SimulationRun run = MakePointRun();
    run.system.start_color.max_color = MakeSrgbColor(0.5f, 0.8f, 0.25f, 0.5f);
    run.system.color_over_lifetime = {.max_color = MakeSrgbColor(0.5f, 0.5f, 0.8f, 0.5f)};
    run.system.color_over_lifetime_enabled = true;
    run.Start();
    REQUIRE(run.Emit(1) == 1);
    CheckSrgbColor(GetParticleColor(run.system, run.simulation.GetParticles()[0]), 64.0f, 102.0f, 51.0f,
                   64.0f / 255.0f);
}

TEST_CASE("ParticleSimulation: start curves use the duration")
{
    SimulationRun run = MakeBurstRun({MakeBurst(2.5f, 1.0f)}, 5.0f);
    run.system.start_size = MakeLine(1.0f);
    run.Start();
    REQUIRE(run.Advance(0.02f, 130) == 1);
    CHECK(std::abs(run.simulation.GetParticles()[0].start_size - 0.5f) < 0.01f);
}

TEST_CASE("ParticleSimulation: random values are independent")
{
    SimulationRun run = MakePointRun();
    run.system.max_particles = 20000;
    run.system.start_size = MakeTwoConstants(1.0f, 3.0f);
    run.system.start_speed = MakeTwoConstants(1.0f, 3.0f);
    run.Start();
    REQUIRE(run.Emit(20000) == 20000);
    double sum_x = 0.0;
    double sum_y = 0.0;
    double sum_xx = 0.0;
    double sum_yy = 0.0;
    double sum_xy = 0.0;
    for (const Particle& particle : run.simulation.GetParticles())
    {
        const double x = particle.start_size;
        const double y = particle.velocity.z;
        sum_x += x;
        sum_y += y;
        sum_xx += x * x;
        sum_yy += y * y;
        sum_xy += x * y;
    }
    constexpr double COUNT = 20000.0;
    const double variance_x = sum_xx - sum_x * sum_x / COUNT;
    const double variance_y = sum_yy - sum_y * sum_y / COUNT;
    REQUIRE(variance_x > 0.0);
    REQUIRE(variance_y > 0.0);
    CHECK(std::abs((sum_xy - sum_x * sum_y / COUNT) / std::sqrt(variance_x * variance_y)) < 0.05);
}

TEST_CASE("ParticleSimulation: the frame rate does not change the count")
{
    for (const MinMaxCurve& rate : {MakeConstant(100.0f), MakeLine(200.0f)})
    {
        size_t min = SIZE_MAX;
        size_t max = 0;
        for (const int frames_per_second : {30, 60, 144})
        {
            CAPTURE(frames_per_second);
            SimulationRun run = MakePointRun();
            run.system.rate_over_time = rate;
            run.system.start_lifetime = MakeConstant(20.0f);
            run.system.max_particles = 2000;
            run.Start();
            const size_t count = run.Advance(1.0f / static_cast<float>(frames_per_second), frames_per_second * 10);
            CHECK(count >= 999);
            CHECK(count <= 1001);
            min = std::min(min, count);
            max = std::max(max, count);
        }
        CHECK(max - min <= 1);
    }
}

TEST_CASE("ParticleSimulation: a steady state does not allocate")
{
    SimulationRun run = MakePointRun();
    run.system.duration = 1.0f;
    run.system.rate_over_time = MakeConstant(1000.0f);
    run.system.start_lifetime = MakeConstant(1.0f);
    run.system.max_particles = 2000;
    run.system.bursts = {MakeBurst(0.5f, 10.0f)};
    run.system.color_over_lifetime_enabled = true;
    run.system.size_over_lifetime_enabled = true;
    run.system.rotation_over_lifetime_enabled = true;
    run.Start();
    run.Advance(0.02f, 100);
    std::set<uint32_t> seeds;
    for (const Particle& particle : run.simulation.GetParticles())
    {
        seeds.insert(particle.seed);
    }
    const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
    const size_t count = run.Advance(0.02f, 100);
    const uint64_t after = SDEngine::Tests::GetThreadAllocationCount();
    CHECK(after - before == 0);
    CHECK(count > 0);
    CHECK(std::ranges::none_of(run.simulation.GetParticles(),
                               [&seeds](const Particle& particle) { return seeds.contains(particle.seed); }));
}

TEST_CASE("ParticleSimulation: ten thousand particles")
{
    for (const std::string_view name : {"light", "heavy", "forces", "noise", "noise4"})
    {
        const bool has_forces = name == "forces";
        const bool is_heavy = has_forces || name == "heavy";
        SimulationRun run = MakeBurstRun({}, 10.0f);
        run.system.max_particles = 10000;
        run.system.start_speed = MakeConstant(5.0f);
        run.system.gravity_modifier = is_heavy ? MakeLine(1.0f) : MakeConstant(1.0f);
        run.system.color_over_lifetime_enabled = is_heavy;
        run.system.color_over_lifetime = MakeColorGradient({1.0f, 1.0f, 1.0f, 1.0f}, {1.0f, 0.0f, 0.0f, 1.0f});
        run.system.size_over_lifetime_enabled = is_heavy;
        run.system.size_over_lifetime = MakeLine(1.0f);
        run.system.rotation_over_lifetime_enabled = is_heavy;
        run.system.rotation_over_lifetime = MakeLine(90.0f);
        run.system.velocity_over_lifetime_enabled = has_forces;
        run.system.velocity_over_lifetime_x = MakeLine(1.0f);
        run.system.velocity_over_lifetime_y = MakeLine(2.0f);
        run.system.velocity_over_lifetime_z = MakeLine(3.0f);
        run.system.force_over_lifetime_enabled = has_forces;
        run.system.force_over_lifetime_x = MakeLine(1.0f);
        run.system.force_over_lifetime_y = MakeLine(2.0f);
        run.system.force_over_lifetime_z = MakeLine(3.0f);
        run.system.force_over_lifetime_randomized = has_forces;
        run.system.limit_velocity_over_lifetime_enabled = has_forces;
        run.system.limit_velocity_speed = MakeLine(1.0f);
        run.system.limit_velocity_dampen = 0.5f;
        run.system.limit_velocity_drag = MakeLine(0.1f);
        run.system.noise_enabled = name.starts_with("noise");
        run.system.noise_octaves = name == "noise4" ? 4 : 1;
        run.Start();
        REQUIRE(run.Emit(10000) == 10000);
        constexpr int COUNT = 100;
        double total = 0.0;
        double max = 0.0;
        for (int i = 0; i < COUNT; ++i)
        {
            const auto begin = std::chrono::steady_clock::now();
            run.Advance(0.02f);
            const std::chrono::duration<double, std::milli> elapsed = std::chrono::steady_clock::now() - begin;
            total += elapsed.count();
            max = std::max(max, elapsed.count());
        }
        CHECK(run.simulation.GetParticles().size() == 10000);
        MESSAGE(name, ": average ", total / COUNT, " ms, max ", max, " ms");
    }
}

TEST_CASE("ParticleSimulation: a huge max particles does not reserve everything")
{
    SimulationRun run = MakePointRun();
    run.system.max_particles = std::numeric_limits<int32_t>::max();
    run.Start();
    const size_t count = run.Advance(0.02f, 50);
    CHECK(count >= 9);
    CHECK(count <= 10);
}

TEST_CASE("ParticleSimulation: a huge rate with a short lifetime")
{
    constexpr int MAX_TRIES = 200001;
    ParticleSystem system;
    system.shape_enabled = false;
    system.start_lifetime = MakeConstant(0.0001f);
    system.rate_over_time = MakeConstant(std::numeric_limits<float>::max());
    system.max_particles = 1000;

    // 先に、出す数だけを数える。上限が無いと、粒の更新が終わらないため。
    SDEngine::Scene::ParticleEmission emission;
    emission.Start(system, 1);
    int tries = 0;
    emission.Advance(system, 0.02f, [&tries](const SDEngine::Scene::ParticleSpawn&) { return ++tries <= MAX_TRIES; });
    REQUIRE(tries <= MAX_TRIES);

    SimulationRun run;
    run.system = system;
    run.Start();
    CHECK(run.Advance(0.02f) <= 1000);
}
