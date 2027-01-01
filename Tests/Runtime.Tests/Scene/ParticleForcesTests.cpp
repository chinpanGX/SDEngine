#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include <doctest/doctest.h>

#include "Core/Math.h"
#include "Scene/ParticleTestHelpers.h"
#include "Scene/Particles/ParticleRandom.h"

using SDEngine::MinMaxCurve;
using SDEngine::MinMaxCurveMode;
using SDEngine::Vector3;
using SDEngine::Scene::GetParticleRatio;
using SDEngine::Scene::Particle;
using SDEngine::Scene::ParticleRandomItem;
using SDEngine::Tests::MakeConstant;
using SDEngine::Tests::MakeLine;
using SDEngine::Tests::MakeTwoConstants;
using SDEngine::Tests::SimulationRun;

namespace
{
    constexpr float STEP_SECONDS = 0.02f;
    constexpr float TOLERANCE = 0.001f;

    // 自分では粒を出さない。Emit した粒は、位置 0 から +Z へ speed で動く。
    [[nodiscard]] SimulationRun MakeRun(float speed, float lifetime = 10.0f)
    {
        SimulationRun run;
        run.system.shape_enabled = false;
        run.system.rate_over_time = MakeConstant(0.0f);
        run.system.start_speed = MakeConstant(speed);
        run.system.start_lifetime = MakeConstant(lifetime);
        return run;
    }

    [[nodiscard]] SimulationRun MakeLimitRun(float speed, float limit, float dampen)
    {
        SimulationRun run = MakeRun(speed);
        run.system.limit_velocity_over_lifetime_enabled = true;
        run.system.limit_velocity_speed = MakeConstant(limit);
        run.system.limit_velocity_dampen = dampen;
        return run;
    }

    void SetVelocity(SimulationRun& run, const MinMaxCurve& x, const MinMaxCurve& y = {}, const MinMaxCurve& z = {})
    {
        run.system.velocity_over_lifetime_enabled = true;
        run.system.velocity_over_lifetime_x = x;
        run.system.velocity_over_lifetime_y = y;
        run.system.velocity_over_lifetime_z = z;
    }

    void SetForce(SimulationRun& run, const MinMaxCurve& x, const MinMaxCurve& y = {}, const MinMaxCurve& z = {})
    {
        run.system.force_over_lifetime_enabled = true;
        run.system.force_over_lifetime_x = x;
        run.system.force_over_lifetime_y = y;
        run.system.force_over_lifetime_z = z;
    }

    void StartWithParticles(SimulationRun& run, uint32_t count = 1)
    {
        run.system.max_particles = static_cast<int32_t>(count);
        run.Start();
        REQUIRE(run.Emit(count) == count);
    }

    [[nodiscard]] const Particle& First(const SimulationRun& run)
    {
        REQUIRE_FALSE(run.simulation.GetParticles().empty());
        return run.simulation.GetParticles().front();
    }

    [[nodiscard]] float SpeedOf(const Particle& particle)
    {
        return SDEngine::Length({particle.velocity.x, particle.velocity.y, particle.velocity.z});
    }

    void CheckNear(const Vector3& actual, const Vector3& expected, float tolerance = TOLERANCE)
    {
        CHECK(std::abs(actual.x - expected.x) <= tolerance);
        CHECK(std::abs(actual.y - expected.y) <= tolerance);
        CHECK(std::abs(actual.z - expected.z) <= tolerance);
    }

    // 1 回進めるごとの速さを比べる。
    void CheckSpeeds(SimulationRun& run, const std::vector<float>& expected)
    {
        for (const float speed : expected)
        {
            run.Advance(STEP_SECONDS);
            CAPTURE(speed);
            CHECK(std::abs(SpeedOf(First(run)) - speed) <= TOLERANCE);
        }
    }

    // 高さ -1 と 1 の、水平な 2 つの曲線の間。
    [[nodiscard]] MinMaxCurve MakeTwoFlatCurves(float scalar)
    {
        return {.min_max_state = MinMaxCurveMode::TwoCurves,
                .scalar = scalar,
                .max_curve = {.keys = {{.time = 0.0f, .value = 1.0f}, {.time = 1.0f, .value = 1.0f}}},
                .min_curve = {.keys = {{.time = 0.0f, .value = -1.0f}, {.time = 1.0f, .value = -1.0f}}}};
    }

    [[nodiscard]] double ComputeCorrelation(const std::vector<float>& a, const std::vector<float>& b)
    {
        REQUIRE(a.size() == b.size());
        REQUIRE_FALSE(a.empty());
        double mean_a = 0.0;
        double mean_b = 0.0;
        for (size_t i = 0; i < a.size(); ++i)
        {
            mean_a += a[i];
            mean_b += b[i];
        }
        mean_a /= static_cast<double>(a.size());
        mean_b /= static_cast<double>(b.size());
        double product = 0.0;
        double square_a = 0.0;
        double square_b = 0.0;
        for (size_t i = 0; i < a.size(); ++i)
        {
            product += (a[i] - mean_a) * (b[i] - mean_b);
            square_a += (a[i] - mean_a) * (a[i] - mean_a);
            square_b += (b[i] - mean_b) * (b[i] - mean_b);
        }
        return product / std::sqrt(square_a * square_b);
    }

    // 軸ごとの RMS が expected で、軸どうしに関係が無い。
    void CheckAxes(const std::vector<Vector3>& values, double expected, double tolerance)
    {
        std::array<std::vector<float>, 3> axes;
        for (const Vector3& value : values)
        {
            axes[0].push_back(value.x);
            axes[1].push_back(value.y);
            axes[2].push_back(value.z);
        }
        for (const std::vector<float>& axis : axes)
        {
            double square = 0.0;
            for (const float value : axis)
            {
                square += static_cast<double>(value) * value;
            }
            CHECK(std::abs(std::sqrt(square / static_cast<double>(axis.size())) - expected) <= tolerance);
        }
        CHECK(std::abs(ComputeCorrelation(axes[0], axes[1])) < 0.05);
        CHECK(std::abs(ComputeCorrelation(axes[1], axes[2])) < 0.05);
        CHECK(std::abs(ComputeCorrelation(axes[2], axes[0])) < 0.05);
    }
}

TEST_CASE("ParticleForces: the speed limit")
{
    SimulationRun run = MakeLimitRun(10.0f, 1.0f, 0.5f);
    StartWithParticles(run);
    CheckSpeeds(run, {6.93779f, 4.91748f, 3.58457f, 2.70518f});
    CHECK(First(run).velocity.x == 0.0f);
    CHECK(First(run).velocity.y == 0.0f);
    CHECK(First(run).velocity.z > 0.0f);
}

TEST_CASE("ParticleForces: the limit keeps slower particles")
{
    const auto play = [](float speed, float limit, float dampen) {
        SimulationRun run = MakeLimitRun(speed, limit, dampen);
        StartWithParticles(run);
        run.Advance(STEP_SECONDS);
        return SpeedOf(First(run));
    };
    CHECK(play(0.5f, 1.0f, 0.5f) == 0.5f);
    CHECK(play(10.0f, 1.0f, 0.0f) == 10.0f);
    CHECK(play(10.0f, 1.0f, 1.0f) == doctest::Approx(1.0f));
    CHECK(play(10.0f, -1.0f, 0.5f) == play(10.0f, 0.0f, 0.5f));
    CHECK(play(10.0f, 0.0f, 0.5f) < 7.0f);
}

TEST_CASE("ParticleForces: force")
{
    SimulationRun run = MakeRun(0.0f);
    SetForce(run, MakeConstant(1.0f));
    StartWithParticles(run);
    run.Advance(STEP_SECONDS, 50);
    CheckNear(First(run).velocity, {1.0f, 0.0f, 0.0f});
    CheckNear(First(run).position, {0.51f, 0.0f, 0.0f});
}

TEST_CASE("ParticleForces: velocity")
{
    SimulationRun run = MakeRun(0.0f);
    SetVelocity(run, MakeConstant(1.0f));
    StartWithParticles(run);
    run.Advance(STEP_SECONDS, 50);
    CheckNear(First(run).position, {1.0f, 0.0f, 0.0f});
    CHECK(First(run).velocity == Vector3{});

    // 更新の途中で出た粒は、年齢のぶん動いた位置から始まる。
    SimulationRun aged = MakeRun(0.0f);
    SetVelocity(aged, MakeConstant(1.0f));
    aged.system.bursts = {SDEngine::Tests::MakeBurst(0.25f, 1.0f)};
    aged.Start();
    REQUIRE(aged.Advance(0.5f) == 1);
    CHECK(First(aged).age == doctest::Approx(0.25f));
    CheckNear(First(aged).position, {0.25f, 0.0f, 0.0f});
    CHECK(First(aged).velocity == Vector3{});
}

TEST_CASE("ParticleForces: the frame rate")
{
    const auto play = [](float seconds, int count) {
        SimulationRun run = MakeLimitRun(10.0f, 1.0f, 0.5f);
        StartWithParticles(run);
        run.Advance(seconds, count);
        return SpeedOf(First(run));
    };
    CHECK(std::abs(play(1.0f / 30.0f, 30) - play(1.0f / 144.0f, 144)) <= 0.05f);
    CHECK(std::abs(play(1.0f / 60.0f, 2) - 5.5f) <= TOLERANCE);
}

TEST_CASE("ParticleForces: the order of one step")
{
    SimulationRun force = MakeLimitRun(0.0f, 1.0f, 0.5f);
    SetForce(force, MakeConstant(100.0f));
    StartWithParticles(force);
    CheckSpeeds(force, {1.65975f, 2.75478f, 3.47723f});

    SimulationRun gravity = MakeLimitRun(0.0f, 1.0f, 0.5f);
    gravity.system.gravity_modifier = MakeConstant(1.0f);
    gravity.step.gravity = {0.0f, -98.1f, 0.0f};
    StartWithParticles(gravity);
    CheckSpeeds(gravity, {1.63468f, 2.71317f, 3.42471f});
}

TEST_CASE("ParticleForces: the limit includes the added velocity")
{
    SimulationRun run = MakeLimitRun(10.0f, 1.0f, 0.5f);
    SetVelocity(run, MakeConstant(5.0f));
    StartWithParticles(run);
    run.Advance(STEP_SECONDS);
    CheckNear(First(run).velocity, {-1.54907f, 0.0f, 6.90187f});
}

TEST_CASE("ParticleForces: drag")
{
    struct Row
    {
        bool by_size;
        bool by_velocity;
        float size;
        float dampen;
        std::vector<float> speeds;
    };
    const std::vector<Row> rows = {
        {false, false, 1.0f, 0.0f, {9.96f, 9.92f}},
        {true, false, 1.0f, 0.0f, {9.96858f}},
        {true, false, 2.0f, 0.0f, {9.87434f}},
        {false, true, 1.0f, 0.0f, {6.0f, 4.56f, 3.72826f, 3.17226f}},
        {true, true, 1.0f, 0.0f, {6.85841f, 5.38067f, 4.47113f, 3.84309f}},
        {false, false, 1.0f, 0.5f, {6.89779f, 4.85109f, 3.50077f, 2.60989f}},
    };
    for (const Row& row : rows)
    {
        CAPTURE(row.by_size);
        CAPTURE(row.by_velocity);
        CAPTURE(row.size);
        CAPTURE(row.dampen);
        SimulationRun run = MakeLimitRun(10.0f, 1.0f, row.dampen);
        run.system.start_size = MakeConstant(row.size);
        run.system.limit_velocity_drag = MakeConstant(2.0f);
        run.system.limit_velocity_multiply_drag_by_size = row.by_size;
        run.system.limit_velocity_multiply_drag_by_velocity = row.by_velocity;
        StartWithParticles(run);
        CheckSpeeds(run, row.speeds);
    }

    SimulationRun added = MakeLimitRun(10.0f, 1.0f, 0.0f);
    added.system.limit_velocity_drag = MakeConstant(10.0f);
    added.system.limit_velocity_multiply_drag_by_size = false;
    added.system.limit_velocity_multiply_drag_by_velocity = false;
    SetVelocity(added, MakeConstant(5.0f));
    StartWithParticles(added);
    added.Advance(STEP_SECONDS);
    CheckNear(First(added).velocity, {-0.08944f, 0.0f, 9.82112f});
}

TEST_CASE("ParticleForces: drag stops at zero")
{
    for (const float speed : {0.1f, 0.0f})
    {
        CAPTURE(speed);
        SimulationRun run = MakeLimitRun(speed, 1.0f, 0.0f);
        run.system.limit_velocity_drag = MakeConstant(1000.0f);
        run.system.limit_velocity_multiply_drag_by_size = false;
        run.system.limit_velocity_multiply_drag_by_velocity = false;
        StartWithParticles(run);
        run.Advance(STEP_SECONDS, 2);
        CHECK(First(run).velocity == Vector3{});
        CHECK(First(run).position == Vector3{});
    }
}

TEST_CASE("ParticleForces: curves use the start of the step")
{
    SimulationRun run = MakeRun(0.0f, 1.0f);
    SetVelocity(run, MakeLine(1.0f), MakeLine(0.0f), MakeLine(0.0f));
    StartWithParticles(run);
    run.Advance(0.025f, 4);
    CheckNear(First(run).position, {0.00375f, 0.0f, 0.0f}, 0.00001f);
}

TEST_CASE("ParticleForces: force curves use the start of the step")
{
    SimulationRun run = MakeRun(0.0f, 1.0f);
    SetForce(run, MakeLine(1.0f));
    StartWithParticles(run);
    run.Advance(0.025f, 4);
    CheckNear(First(run).velocity, {0.00375f, 0.0f, 0.0f}, 0.000001f);
    CheckNear(First(run).position, {0.00015625f, 0.0f, 0.0f}, 0.000001f);
}

TEST_CASE("ParticleForces: limit curves use the start of the step")
{
    SimulationRun limit = MakeLimitRun(10.0f, 1.0f, 1.0f);
    limit.system.start_lifetime = MakeConstant(1.0f);
    // 1 から 0 への直線。
    limit.system.limit_velocity_speed = {
        .min_max_state = MinMaxCurveMode::Curve,
        .scalar = 10.0f,
        .max_curve = {.keys = {{.time = 0.0f, .value = 1.0f, .in_slope = -1.0f, .out_slope = -1.0f},
                               {.time = 1.0f, .value = 0.0f, .in_slope = -1.0f, .out_slope = -1.0f}}}};
    StartWithParticles(limit);
    limit.Advance(0.025f, 4);
    CHECK(std::abs(SpeedOf(First(limit)) - 9.25f) <= TOLERANCE);

    SimulationRun drag = MakeLimitRun(10.0f, 1.0f, 0.0f);
    drag.system.start_lifetime = MakeConstant(1.0f);
    drag.system.limit_velocity_drag = MakeLine(100.0f);
    drag.system.limit_velocity_multiply_drag_by_size = false;
    drag.system.limit_velocity_multiply_drag_by_velocity = false;
    StartWithParticles(drag);
    drag.Advance(0.025f, 4);
    CHECK(std::abs(SpeedOf(First(drag)) - 9.625f) <= TOLERANCE);
}

TEST_CASE("ParticleForces: random values")
{
    constexpr uint32_t COUNT = 20000;
    constexpr int STEPS = 50;
    const MinMaxCurve constants = MakeTwoConstants(-10.0f, 10.0f);
    const MinMaxCurve curves = MakeTwoFlatCurves(10.0f);

    SUBCASE("velocity")
    {
        SimulationRun run = MakeRun(0.0f);
        SetVelocity(run, constants, constants, constants);
        StartWithParticles(run, COUNT);
        run.Advance(STEP_SECONDS);
        const std::vector<Particle> first = run.CopyParticles();
        run.Advance(STEP_SECONDS, STEPS - 1);
        std::vector<Vector3> positions;
        float largest_change = 0.0f;
        for (size_t i = 0; i < COUNT; ++i)
        {
            const Vector3& position = run.simulation.GetParticles()[i].position;
            positions.push_back(position);
            largest_change = std::max(largest_change, std::abs(position.x - first[i].position.x * STEPS));
        }
        CHECK(largest_change <= TOLERANCE);
        CheckAxes(positions, 5.77, 0.1);
    }

    SUBCASE("force")
    {
        for (const MinMaxCurve* curve : {&constants, &curves})
        {
            for (const bool is_randomized : {false, true})
            {
                CAPTURE(static_cast<int>(curve->min_max_state));
                CAPTURE(is_randomized);
                SimulationRun run = MakeRun(0.0f);
                SetForce(run, *curve, *curve, *curve);
                run.system.force_over_lifetime_randomized = is_randomized;
                StartWithParticles(run, COUNT);
                run.Advance(STEP_SECONDS);
                const std::vector<Particle> first = run.CopyParticles();
                run.Advance(STEP_SECONDS, STEPS - 1);
                std::vector<Vector3> velocities;
                float largest_change = 0.0f;
                for (size_t i = 0; i < COUNT; ++i)
                {
                    const Vector3& velocity = run.simulation.GetParticles()[i].velocity;
                    velocities.push_back(velocity);
                    largest_change = std::max(largest_change, std::abs(velocity.x - first[i].velocity.x * STEPS));
                }
                CHECK((largest_change <= TOLERANCE) == !is_randomized);
                // 50 回引き直すと、10 / √3 × 0.02 × √50 になる。
                CheckAxes(velocities, is_randomized ? 0.816 : 5.77, is_randomized ? 0.03 : 0.1);
            }
        }
    }
}

TEST_CASE("ParticleForces: random limit values")
{
    constexpr uint32_t COUNT = 20000;
    // 割合の平均が 0.5 で、2 回目も同じ割合になる。1 回目の割合を返す。
    const auto play = [](SimulationRun& run, const auto& to_ratio) {
        StartWithParticles(run, COUNT);
        std::array<std::vector<float>, 2> ratios;
        for (std::vector<float>& values : ratios)
        {
            const std::vector<Particle> before = run.CopyParticles();
            run.Advance(STEP_SECONDS);
            for (size_t i = 0; i < COUNT; ++i)
            {
                values.push_back(to_ratio(SpeedOf(before[i]), SpeedOf(run.simulation.GetParticles()[i])));
            }
        }
        double sum = 0.0;
        float largest_change = 0.0f;
        for (size_t i = 0; i < COUNT; ++i)
        {
            sum += ratios[0][i];
            largest_change = std::max(largest_change, std::abs(ratios[1][i] - ratios[0][i]));
        }
        CHECK(std::abs(sum / COUNT - 0.5) <= 0.01);
        CHECK(largest_change <= 0.0001f);
        return ratios[0];
    };

    SimulationRun limit = MakeLimitRun(10.0f, 1.0f, 1.0f);
    limit.system.limit_velocity_speed = MakeTwoConstants(1.0f, 9.0f);
    const std::vector<float> limits = play(limit, [](float, float after) { return (after - 1.0f) / 8.0f; });

    SimulationRun drag = MakeLimitRun(10.0f, 1.0f, 0.0f);
    drag.system.limit_velocity_drag = MakeTwoConstants(0.0f, 100.0f);
    drag.system.limit_velocity_multiply_drag_by_size = false;
    drag.system.limit_velocity_multiply_drag_by_velocity = false;
    const std::vector<float> drags = play(drag, [](float before, float after) { return (before - after) / 2.0f; });

    CHECK(std::abs(ComputeCorrelation(limits, drags)) < 0.05);
}

TEST_CASE("ParticleForces: mixed velocity modes")
{
    SimulationRun run = MakeRun(0.0f, 1.0f);
    SetVelocity(run, MakeConstant(1.0f), MakeLine(1.0f), MakeTwoConstants(1.0f, 3.0f));
    StartWithParticles(run);
    run.Advance(0.025f, 4);
    CHECK(First(run).position == Vector3{});

    // 1 つの軸だけが違うときも同じ。
    SetVelocity(run, MakeConstant(1.0f), MakeConstant(1.0f), MakeLine(1.0f));
    run.Advance(0.025f, 4);
    CHECK(First(run).position == Vector3{});
    SetVelocity(run, MakeConstant(1.0f), MakeConstant(1.0f), MakeConstant(1.0f));
    run.Advance(0.025f, 4);
    CheckNear(First(run).position, {0.1f, 0.1f, 0.1f});
}

TEST_CASE("ParticleForces: mixed force modes")
{
    constexpr float FORCE_TOLERANCE = 0.00001f;
    const auto play = [](const MinMaxCurve& x, const MinMaxCurve& y, const MinMaxCurve& z) {
        SimulationRun run = MakeRun(0.0f, 1.0f);
        SetForce(run, x, y, z);
        StartWithParticles(run);
        run.Advance(0.025f, 4);
        return First(run);
    };

    const Particle constant = play(MakeConstant(1.0f), MakeLine(1.0f), MakeTwoConstants(1.0f, 3.0f));
    CheckNear(constant.velocity, {0.1f, 0.1f, 0.3f}, FORCE_TOLERANCE);

    const Particle random = play(MakeTwoConstants(1.0f, 3.0f), MakeConstant(4.0f), MakeTwoConstants(2.0f, 6.0f));
    const float ratio_x = GetParticleRatio(random.seed, ParticleRandomItem::ForceOverLifetimeX);
    const float ratio_y = GetParticleRatio(random.seed, ParticleRandomItem::ForceOverLifetimeY);
    const float ratio_z = GetParticleRatio(random.seed, ParticleRandomItem::ForceOverLifetimeZ);
    CheckNear(random.velocity, {0.1f * (1.0f + 2.0f * ratio_x), 0.4f * ratio_y, 0.1f * (2.0f + 4.0f * ratio_z)},
              FORCE_TOLERANCE);

    MinMaxCurve two_curves = MakeLine(2.0f);
    two_curves.min_max_state = MinMaxCurveMode::TwoCurves;
    const Particle curve = play(MakeLine(1.0f), two_curves, MakeConstant(5.0f));
    CheckNear(curve.velocity, {0.00375f, 0.0075f, 0.0f}, FORCE_TOLERANCE);
}

TEST_CASE("ParticleForces: disabled parts change nothing")
{
    SimulationRun plain = MakeRun(5.0f);
    plain.system.gravity_modifier = MakeConstant(1.0f);
    plain.step.gravity = {0.3f, -9.81f, 0.7f};
    SimulationRun filled = plain;
    SetVelocity(filled, MakeConstant(1.0f), MakeConstant(2.0f), MakeConstant(3.0f));
    SetForce(filled, MakeConstant(1.0f), MakeConstant(2.0f), MakeConstant(3.0f));
    filled.system.velocity_over_lifetime_enabled = false;
    filled.system.force_over_lifetime_enabled = false;
    filled.system.limit_velocity_speed = MakeConstant(0.5f);
    filled.system.limit_velocity_dampen = 1.0f;
    filled.system.limit_velocity_drag = MakeConstant(10.0f);
    StartWithParticles(plain);
    StartWithParticles(filled);
    plain.Advance(STEP_SECONDS, 50);
    filled.Advance(STEP_SECONDS, 50);
    CHECK(First(filled).position == First(plain).position);
    CHECK(First(filled).velocity == First(plain).velocity);
}
