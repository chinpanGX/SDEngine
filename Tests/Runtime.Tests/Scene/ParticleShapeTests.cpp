#include <algorithm>
#include <array>
#include <bit>
#include <cfloat>
#include <cmath>
#include <limits>
#include <numbers>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "Scene/ParticleTestHelpers.h"
#include "Scene/Particles/ParticleRandom.h"
#include "Scene/Particles/ParticleShape.h"

using SDEngine::Vector3;
using SDEngine::Scene::Particle;
using SDEngine::Scene::ParticleRandom;
using SDEngine::Scene::ParticleRandomItem;
using SDEngine::Scene::ParticleShapeSample;
using SDEngine::Scene::ParticleShapeType;
using SDEngine::Scene::ParticleSystem;
using SDEngine::Scene::SampleParticleShape;
using SDEngine::Tests::MakeBurst;
using SDEngine::Tests::MakeConstant;
using SDEngine::Tests::MakeTwoConstants;
using SDEngine::Tests::SimulationRun;

namespace
{
    constexpr int SAMPLE_COUNT = 20000;
    constexpr double DEGREES = 180.0 / std::numbers::pi;
    constexpr ParticleShapeType SHAPES[] = {ParticleShapeType::Sphere, ParticleShapeType::Hemisphere,
                                            ParticleShapeType::Cone,   ParticleShapeType::Box,
                                            ParticleShapeType::Circle, ParticleShapeType::Edge};

    struct Spread
    {
        double max_radius = 0.0;
        double mean_radius = 0.0;
        double max_angle = 0.0;
        double mean_angle = 0.0;
    };

    struct Bounds
    {
        Vector3 min{FLT_MAX, FLT_MAX, FLT_MAX};
        Vector3 max{-FLT_MAX, -FLT_MAX, -FLT_MAX};
    };

    [[nodiscard]] ParticleSystem MakeShape(ParticleShapeType type)
    {
        ParticleSystem system;
        system.shape_type = type;
        return system;
    }

    [[nodiscard]] std::vector<ParticleShapeSample> Sample(const ParticleSystem& system, int count = SAMPLE_COUNT)
    {
        ParticleRandom random(1, ParticleRandomItem::Shape);
        std::vector<ParticleShapeSample> samples;
        for (int i = 0; i < count; ++i)
        {
            samples.push_back(SampleParticleShape(system, random));
        }
        return samples;
    }

    // 速さが 1 の粒だけに使う。
    [[nodiscard]] std::vector<ParticleShapeSample> ToSamples(std::span<const Particle> particles)
    {
        std::vector<ParticleShapeSample> samples;
        for (const Particle& particle : particles)
        {
            samples.push_back({particle.position, particle.velocity});
        }
        return samples;
    }

    [[nodiscard]] double GetLength(const Vector3& value)
    {
        return std::hypot(static_cast<double>(value.x), static_cast<double>(value.y), static_cast<double>(value.z));
    }

    // 前（+Z）との角度。acos は 0 度と 180 度の近くで誤差が大きいので使わない。
    [[nodiscard]] double GetAngle(const Vector3& direction)
    {
        return std::atan2(std::hypot(static_cast<double>(direction.x), static_cast<double>(direction.y)),
                          static_cast<double>(direction.z)) *
               DEGREES;
    }

    [[nodiscard]] bool IsNear(double value, double expected, double tolerance)
    {
        return std::abs(value - expected) <= tolerance;
    }

    [[nodiscard]] bool IsNear(const Vector3& value, const Vector3& expected, double tolerance)
    {
        return IsNear(value.x, expected.x, tolerance) && IsNear(value.y, expected.y, tolerance) &&
               IsNear(value.z, expected.z, tolerance);
    }

    [[nodiscard]] Vector3 Divide(const Vector3& value, double divisor)
    {
        return {static_cast<float>(value.x / divisor), static_cast<float>(value.y / divisor),
                static_cast<float>(value.z / divisor)};
    }

    [[nodiscard]] bool IsFinite(const Vector3& value)
    {
        return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
    }

    [[nodiscard]] Spread GetSpread(const std::vector<ParticleShapeSample>& samples)
    {
        Spread spread;
        for (const ParticleShapeSample& sample : samples)
        {
            const double radius = GetLength(sample.position);
            const double angle = GetAngle(sample.direction);
            spread.max_radius = std::max(spread.max_radius, radius);
            spread.max_angle = std::max(spread.max_angle, angle);
            spread.mean_radius += radius / static_cast<double>(samples.size());
            spread.mean_angle += angle / static_cast<double>(samples.size());
        }
        return spread;
    }

    [[nodiscard]] Bounds GetBounds(const std::vector<ParticleShapeSample>& samples)
    {
        Bounds bounds;
        for (const ParticleShapeSample& sample : samples)
        {
            const Vector3& position = sample.position;
            bounds.min = {std::min(bounds.min.x, position.x), std::min(bounds.min.y, position.y),
                          std::min(bounds.min.z, position.z)};
            bounds.max = {std::max(bounds.max.x, position.x), std::max(bounds.max.y, position.y),
                          std::max(bounds.max.z, position.z)};
        }
        return bounds;
    }

    void CheckSameFiniteSamples(const ParticleSystem& left, const ParticleSystem& right)
    {
        const auto a = Sample(left, 1000);
        const auto b = Sample(right, 1000);
        for (size_t i = 0; i < a.size(); ++i)
        {
            CAPTURE(i);
            CHECK(std::bit_cast<std::array<uint32_t, 6>>(a[i]) == std::bit_cast<std::array<uint32_t, 6>>(b[i]));
            CHECK(IsFinite(a[i].position));
            CHECK(IsFinite(a[i].direction));
        }
    }

    void CheckEvenSections(const std::array<int, 8>& counts)
    {
        for (const int count : counts)
        {
            CHECK(IsNear(static_cast<double>(count) / SAMPLE_COUNT, 0.125, 0.015));
        }
    }
}

TEST_CASE("ParticleShape: spread of each shape")
{
    struct Case
    {
        ParticleShapeType type;
        double max_radius;
        double mean_radius;
        double mean_angle;
        double mean_angle_tolerance;
        double max_angle;
        double max_angle_tolerance;
    };
    // Sphere の最大の角度は 177〜180、Box の最大の半径は角までの長さより小さいことだけを見る。
    constexpr Case CASES[] = {
        {ParticleShapeType::Cone, 1.0, 0.667, 17.1, 0.5, 25.0, 0.1},
        {ParticleShapeType::Sphere, 1.0, 0.750, 90.0, 1.2, 178.5, 1.5},
        {ParticleShapeType::Hemisphere, 1.0, 0.750, 57.3, 0.7, 90.0, 0.1},
        {ParticleShapeType::Box, 0.0, 0.480, 0.0, 0.5, 0.0, 0.001},
        {ParticleShapeType::Circle, 1.0, 0.667, 90.0, 0.5, 90.0, 0.001},
        {ParticleShapeType::Edge, 1.0, 0.500, 90.0, 0.5, 90.0, 0.001},
    };
    for (const Case& value : CASES)
    {
        CAPTURE(static_cast<int>(value.type));
        const auto samples = Sample(MakeShape(value.type));
        const Spread spread = GetSpread(samples);
        CAPTURE(spread.max_radius);
        CAPTURE(spread.mean_radius);
        CAPTURE(spread.max_angle);
        CAPTURE(spread.mean_angle);
        if (value.type == ParticleShapeType::Box)
        {
            const Bounds bounds = GetBounds(samples);
            CHECK(IsNear(bounds.min, {-0.5f, -0.5f, -0.5f}, 0.005));
            CHECK(IsNear(bounds.max, {0.5f, 0.5f, 0.5f}, 0.005));
            CHECK(std::min({bounds.min.x, bounds.min.y, bounds.min.z}) >= -0.5f);
            CHECK(std::max({bounds.max.x, bounds.max.y, bounds.max.z}) <= 0.5f);
        }
        else
        {
            CHECK(IsNear(spread.max_radius, value.max_radius, 0.005));
        }
        CHECK(IsNear(spread.mean_radius, value.mean_radius, 0.01));
        CHECK(IsNear(spread.mean_angle, value.mean_angle, value.mean_angle_tolerance));
        CHECK(IsNear(spread.max_angle, value.max_angle, value.max_angle_tolerance));
    }
}

TEST_CASE("ParticleShape: the cone direction follows the radius")
{
    ParticleSystem system = MakeShape(ParticleShapeType::Cone);
    system.shape_radius = 2.0f;
    for (const ParticleShapeSample& sample : Sample(system))
    {
        const double expected = std::atan(std::tan(25.0 / DEGREES) * GetLength(sample.position) / 2.0) * DEGREES;
        CHECK(IsNear(GetAngle(sample.direction), expected, 0.001));
    }
}

TEST_CASE("ParticleShape: thickness")
{
    ParticleSystem cone = MakeShape(ParticleShapeType::Cone);
    cone.shape_radius_thickness = 0.0f;
    for (const ParticleShapeSample& sample : Sample(cone))
    {
        CHECK(IsNear(GetLength(sample.position), 1.0, 0.0001));
        CHECK(IsNear(GetAngle(sample.direction), 25.0, 0.001));
    }

    cone.shape_radius_thickness = 0.5f;
    int outer_count = 0;
    double min_radius = 1.0;
    double max_radius = 0.0;
    for (const ParticleShapeSample& sample : Sample(cone))
    {
        const double radius = GetLength(sample.position);
        CHECK(radius <= 1.0001);
        min_radius = std::min(min_radius, radius);
        max_radius = std::max(max_radius, radius);
        outer_count += radius * radius > 0.75 ? 1 : 0;
    }
    CHECK(IsNear(min_radius, 0.7071, 0.001));
    CHECK(IsNear(max_radius, 1.0, 0.001));
    CHECK(IsNear(static_cast<double>(outer_count) / SAMPLE_COUNT, 0.5, 0.02));

    ParticleSystem sphere = MakeShape(ParticleShapeType::Sphere);
    sphere.shape_radius_thickness = 0.0f;
    for (const ParticleShapeSample& sample : Sample(sphere))
    {
        CHECK(IsNear(GetLength(sample.position), 1.0, 0.0001));
        CHECK(IsNear(sample.position, sample.direction, 0.0001));
    }

    sphere.shape_radius_thickness = 0.5f;
    const auto samples = Sample(sphere);
    min_radius = 1.0;
    for (const ParticleShapeSample& sample : samples)
    {
        const double radius = GetLength(sample.position);
        min_radius = std::min(min_radius, radius);
        CHECK(IsNear(Divide(sample.position, radius), sample.direction, 0.0001));
    }
    const Spread spread = GetSpread(samples);
    CHECK(IsNear(min_radius, 0.5, 0.001));
    CHECK(IsNear(spread.max_radius, 1.0, 0.001));
    CHECK(IsNear(spread.mean_radius, 0.804, 0.01));
}

TEST_CASE("ParticleShape: arc")
{
    struct Case
    {
        ParticleShapeType type;
        float arc;
        double mean_tolerance;
    };
    for (const Case& value : {Case{ParticleShapeType::Cone, 90.0f, 1.0}, Case{ParticleShapeType::Sphere, 180.0f, 2.0}})
    {
        CAPTURE(value.arc);
        ParticleSystem system = MakeShape(value.type);
        system.shape_arc = value.arc;
        // 丸めの誤差で少しだけ負になった値が、-180 度や 360 度に見えないようにする。
        const auto snap = [](float coordinate) {
            return coordinate < 0.0f && coordinate >= -0.000001f ? 0.0f : coordinate;
        };
        double min = 360.0;
        double max = -360.0;
        double mean = 0.0;
        for (const ParticleShapeSample& sample : Sample(system))
        {
            CHECK(sample.position.y >= -0.000001f);
            if (value.type == ParticleShapeType::Cone)
            {
                CHECK(sample.position.x >= -0.000001f);
            }
            const double angle = std::atan2(snap(sample.position.y), snap(sample.position.x)) * DEGREES;
            min = std::min(min, angle);
            max = std::max(max, angle);
            mean += angle / SAMPLE_COUNT;
        }
        CHECK(IsNear(min, 0.0, 0.2));
        CHECK(IsNear(max, value.arc, 0.2));
        CHECK(IsNear(mean, value.arc / 2.0, value.mean_tolerance));
    }
}

TEST_CASE("ParticleShape: a zero radius still spreads")
{
    ParticleSystem system = MakeShape(ParticleShapeType::Cone);
    system.shape_radius = 0.0f;
    const Spread spread = GetSpread(Sample(system));
    CHECK(spread.max_radius <= 0.0001);
    CHECK(IsNear(spread.mean_angle, 17.1, 0.5));
}

TEST_CASE("ParticleShape: circle, edge and box directions")
{
    for (const ParticleShapeSample& sample : Sample(MakeShape(ParticleShapeType::Circle)))
    {
        CHECK(sample.position.z == 0.0f);
        CHECK(sample.direction.z == 0.0f);
        CHECK(IsNear(Divide(sample.position, GetLength(sample.position)), sample.direction, 0.0001));
    }
    for (const ParticleShapeSample& sample : Sample(MakeShape(ParticleShapeType::Edge)))
    {
        CHECK(sample.position.y == 0.0f);
        CHECK(sample.position.z == 0.0f);
        CHECK(sample.direction == Vector3{0.0f, 1.0f, 0.0f});
    }
    for (const ParticleShapeSample& sample : Sample(MakeShape(ParticleShapeType::Box)))
    {
        CHECK(sample.direction == Vector3{0.0f, 0.0f, 1.0f});
    }
}

TEST_CASE("ParticleShape: scale and rotation")
{
    ParticleSystem box = MakeShape(ParticleShapeType::Box);
    box.shape_scale = {2.0f, 4.0f, 6.0f};
    const auto box_samples = Sample(box);
    const Bounds box_bounds = GetBounds(box_samples);
    CHECK(IsNear(box_bounds.min, {-1.0f, -2.0f, -3.0f}, 0.01));
    CHECK(IsNear(box_bounds.max, {1.0f, 2.0f, 3.0f}, 0.01));
    for (const ParticleShapeSample& sample : box_samples)
    {
        CHECK(IsNear(sample.direction, {0.0f, 0.0f, 1.0f}, 0.0001));
    }

    ParticleSystem rotated = MakeShape(ParticleShapeType::Box);
    rotated.shape_rotation = {90.0f, 0.0f, 0.0f};
    for (const ParticleShapeSample& sample : Sample(rotated))
    {
        CHECK(IsNear(sample.direction, {0.0f, -1.0f, 0.0f}, 0.0001));
    }

    ParticleSystem deep_cone = MakeShape(ParticleShapeType::Cone);
    deep_cone.shape_scale = {1.0f, 1.0f, 3.0f};
    const auto deep_samples = Sample(deep_cone);
    const Spread deep_spread = GetSpread(deep_samples);
    const Bounds deep_bounds = GetBounds(deep_samples);
    CHECK(IsNear(deep_spread.max_radius, 1.0, 0.005));
    CHECK(IsNear(deep_spread.mean_angle, 5.91, 0.5));
    CHECK(deep_bounds.min.z == 0.0f);
    CHECK(deep_bounds.max.z == 0.0f);

    ParticleSystem wide_cone = MakeShape(ParticleShapeType::Cone);
    wide_cone.shape_scale = {3.0f, 1.0f, 1.0f};
    const auto wide_samples = Sample(wide_cone);
    const Bounds wide_bounds = GetBounds(wide_samples);
    CHECK(IsNear(wide_bounds.min.x, -3.0, 0.05));
    CHECK(IsNear(wide_bounds.max.x, 3.0, 0.05));
    CHECK(IsNear(wide_bounds.min.y, -1.0, 0.02));
    CHECK(IsNear(wide_bounds.max.y, 1.0, 0.02));
    CHECK(wide_bounds.min.z == 0.0f);
    CHECK(wide_bounds.max.z == 0.0f);
    CHECK(IsNear(GetSpread(wide_samples).mean_angle, 31.7, 0.5));
}

TEST_CASE("ParticleShape: rotation order")
{
    ParticleSystem box = MakeShape(ParticleShapeType::Box);
    box.shape_rotation = {90.0f, 90.0f, 0.0f};
    CHECK(IsNear(Sample(box, 1)[0].direction, {0.0f, -1.0f, 0.0f}, 0.0001));

    ParticleSystem edge = MakeShape(ParticleShapeType::Edge);
    edge.shape_rotation = {90.0f, 0.0f, 90.0f};
    CHECK(IsNear(Sample(edge, 1)[0].direction, {-1.0f, 0.0f, 0.0f}, 0.0001));
}

TEST_CASE("ParticleShape: scale, rotation and position together")
{
    ParticleSystem system = MakeShape(ParticleShapeType::Circle);
    system.shape_radius_thickness = 0.0f;
    system.shape_scale = {2.0f, 3.0f, 1.0f};
    system.shape_rotation = {0.0f, 0.0f, 90.0f};
    system.shape_position = {1.0f, 0.0f, 0.0f};
    const auto samples = Sample(system);
    const Bounds bounds = GetBounds(samples);
    CHECK(IsNear(bounds.min, {-2.0f, -2.0f, 0.0f}, 0.01));
    CHECK(IsNear(bounds.max, {4.0f, 2.0f, 0.0f}, 0.01));
    for (const ParticleShapeSample& sample : samples)
    {
        CHECK(IsNear(GetLength(sample.direction), 1.0, 0.0001));
    }
}

TEST_CASE("ParticleShape: emit uses the position and direction")
{
    SimulationRun run;
    run.system.rate_over_time = MakeConstant(0.0f);
    run.system.start_speed = MakeConstant(5.0f);
    run.system.shape_type = ParticleShapeType::Circle;
    run.system.shape_radius_thickness = 0.0f;
    run.system.shape_scale = {2.0f, 3.0f, 1.0f};
    run.step.position_scale = {2.0f, 2.0f, 2.0f};
    run.step.velocity_scale = {3.0f, 3.0f, 3.0f};
    run.Start();
    REQUIRE(run.Emit(100) == 100);
    for (const Particle& particle : run.simulation.GetParticles())
    {
        const double x = particle.position.x / 4.0;
        const double y = particle.position.y / 6.0;
        CHECK(IsNear(x * x + y * y, 1.0, 0.001));
        CHECK(particle.position.z == 0.0f);
        CHECK(IsNear(GetLength(particle.velocity), 15.0, 0.001));
        CHECK(particle.velocity.z == 0.0f);
    }
}

TEST_CASE("ParticleShape: advance and prewarm use the shape")
{
    SimulationRun rate;
    rate.system.shape_type = ParticleShapeType::Circle;
    rate.system.shape_radius_thickness = 0.0f;
    rate.system.start_speed = MakeConstant(1.0f);
    SimulationRun burst = rate;
    SimulationRun prewarm = rate;

    rate.Start();
    CHECK(rate.Advance(1.0f) == 10);

    burst.system.rate_over_time = MakeConstant(0.0f);
    burst.system.bursts = {MakeBurst(0.0f, 100.0f)};
    burst.Start();
    CHECK(burst.Advance(0.5f) == 100);

    prewarm.system.prewarm = true;
    prewarm.Start();
    CHECK(IsNear(static_cast<double>(prewarm.simulation.GetParticles().size()), 49.0, 1.0));

    for (const SimulationRun* run : {&rate, &burst, &prewarm})
    {
        for (const Particle& particle : run->simulation.GetParticles())
        {
            const double radius = GetLength(particle.position);
            CHECK(IsNear(radius, 1.0 + particle.age, 0.001));
            CHECK(particle.position.z == 0.0f);
            CHECK(particle.velocity.z == 0.0f);
            CHECK(IsNear(GetLength(particle.velocity), 1.0, 0.001));
            CHECK(IsNear(Divide(particle.position, radius), particle.velocity, 0.001));
        }
    }
}

TEST_CASE("ParticleShape: emitted particles spread evenly")
{
    SimulationRun cone;
    cone.system.max_particles = SAMPLE_COUNT;
    cone.system.rate_over_time = MakeConstant(0.0f);
    cone.system.start_speed = MakeConstant(1.0f);
    SimulationRun box = cone;

    cone.Start();
    REQUIRE(cone.Emit(SAMPLE_COUNT) == SAMPLE_COUNT);
    const Spread spread = GetSpread(ToSamples(cone.simulation.GetParticles()));
    CHECK(IsNear(spread.max_radius, 1.0, 0.005));
    CHECK(IsNear(spread.mean_radius, 0.667, 0.01));
    CHECK(IsNear(spread.mean_angle, 17.1, 0.5));
    std::array<int, 8> cone_counts{};
    for (const Particle& particle : cone.simulation.GetParticles())
    {
        const double radius = GetLength(particle.position);
        ++cone_counts[(particle.position.x > 0.0f ? 1 : 0) + (particle.position.y > 0.0f ? 2 : 0) +
                      (radius * radius > 0.5 ? 4 : 0)];
    }
    CheckEvenSections(cone_counts);

    box.system.shape_type = ParticleShapeType::Box;
    box.Start();
    REQUIRE(box.Emit(SAMPLE_COUNT) == SAMPLE_COUNT);
    std::array<int, 8> box_counts{};
    for (const Particle& particle : box.simulation.GetParticles())
    {
        ++box_counts[(particle.position.x > 0.0f ? 1 : 0) + (particle.position.y > 0.0f ? 2 : 0) +
                     (particle.position.z > 0.0f ? 4 : 0)];
    }
    CheckEvenSections(box_counts);
}

TEST_CASE("ParticleShape: the shape does not change other random values")
{
    SimulationRun edge;
    edge.system.start_size = MakeTwoConstants(1.0f, 3.0f);
    edge.system.start_lifetime = MakeTwoConstants(1.0f, 3.0f);
    SimulationRun sphere = edge;
    edge.system.shape_type = ParticleShapeType::Edge;
    sphere.system.shape_type = ParticleShapeType::Sphere;
    edge.Start();
    sphere.Start();
    REQUIRE(edge.Emit(100) == 100);
    REQUIRE(sphere.Emit(100) == 100);
    const auto left = edge.simulation.GetParticles();
    const auto right = sphere.simulation.GetParticles();
    for (size_t i = 0; i < left.size(); ++i)
    {
        CHECK(left[i].start_size == right[i].start_size);
        CHECK(left[i].lifetime == right[i].lifetime);
        CHECK(left[i].seed == right[i].seed);
    }
}

TEST_CASE("ParticleShape: extreme values stay finite")
{
    struct Case
    {
        float ParticleSystem::* field;
        float value;
        float limited;
    };
    constexpr Case CASES[] = {
        {&ParticleSystem::shape_radius_thickness, -1.0f, 0.0f},
        {&ParticleSystem::shape_radius_thickness, 2.0f, 1.0f},
        {&ParticleSystem::shape_angle, 90.0f, 90.0f},
        {&ParticleSystem::shape_angle, 120.0f, 90.0f},
        {&ParticleSystem::shape_arc, -90.0f, 0.0f},
        {&ParticleSystem::shape_arc, 720.0f, 360.0f},
    };
    for (const ParticleShapeType type : SHAPES)
    {
        CAPTURE(static_cast<int>(type));
        ParticleSystem flat = MakeShape(type);
        flat.shape_scale = {0.0f, 0.0f, 0.0f};
        for (const ParticleShapeSample& sample : Sample(flat, 1000))
        {
            CHECK(sample.position == Vector3{});
            CHECK(sample.direction == Vector3{0.0f, 0.0f, 1.0f});
        }
        for (const Case& value : CASES)
        {
            CAPTURE(value.value);
            ParticleSystem system = MakeShape(type);
            system.*value.field = value.value;
            ParticleSystem limited = MakeShape(type);
            limited.*value.field = value.limited;
            CheckSameFiniteSamples(system, limited);
            for (const ParticleShapeSample& sample : Sample(system, 1000))
            {
                CHECK(IsNear(GetLength(sample.direction), 1.0, 0.0001));
                if (type == ParticleShapeType::Cone && value.field == &ParticleSystem::shape_angle)
                {
                    CHECK(IsNear(GetAngle(sample.direction), 90.0, 0.1));
                }
            }
        }
    }
}

TEST_CASE("ParticleShape: invalid numbers use the default")
{
    struct Case
    {
        float& (*get_field)(ParticleSystem&);
        float default_value;
    };
    constexpr Case CASES[] = {
        {[](ParticleSystem& system) -> float& { return system.shape_radius; }, 1.0f},
        {[](ParticleSystem& system) -> float& { return system.shape_radius_thickness; }, 1.0f},
        {[](ParticleSystem& system) -> float& { return system.shape_angle; }, 25.0f},
        {[](ParticleSystem& system) -> float& { return system.shape_arc; }, 360.0f},
        {[](ParticleSystem& system) -> float& { return system.shape_position.x; }, 0.0f},
        {[](ParticleSystem& system) -> float& { return system.shape_position.y; }, 0.0f},
        {[](ParticleSystem& system) -> float& { return system.shape_position.z; }, 0.0f},
        {[](ParticleSystem& system) -> float& { return system.shape_rotation.x; }, 0.0f},
        {[](ParticleSystem& system) -> float& { return system.shape_rotation.y; }, 0.0f},
        {[](ParticleSystem& system) -> float& { return system.shape_rotation.z; }, 0.0f},
        {[](ParticleSystem& system) -> float& { return system.shape_scale.x; }, 1.0f},
        {[](ParticleSystem& system) -> float& { return system.shape_scale.y; }, 1.0f},
        {[](ParticleSystem& system) -> float& { return system.shape_scale.z; }, 1.0f},
    };
    for (const ParticleShapeType type : SHAPES)
    {
        CAPTURE(static_cast<int>(type));
        ParticleSystem source = MakeShape(type);
        source.shape_radius = 2.0f;
        source.shape_radius_thickness = 0.5f;
        source.shape_angle = 40.0f;
        source.shape_arc = 90.0f;
        source.shape_position = {1.0f, 2.0f, 3.0f};
        source.shape_rotation = {10.0f, 20.0f, 30.0f};
        source.shape_scale = {2.0f, 3.0f, 4.0f};
        for (size_t i = 0; i < std::size(CASES); ++i)
        {
            CAPTURE(i);
            ParticleSystem expected = source;
            CASES[i].get_field(expected) = CASES[i].default_value;
            for (const float invalid :
                 {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()})
            {
                ParticleSystem system = source;
                CASES[i].get_field(system) = invalid;
                CheckSameFiniteSamples(system, expected);
            }
        }
    }
}

TEST_CASE("ParticleShape: disabled")
{
    ParticleSystem system;
    system.shape_enabled = false;
    system.shape_position = {1.0f, 2.0f, 3.0f};
    system.shape_rotation = {90.0f, 0.0f, 0.0f};
    for (const ParticleShapeSample& sample : Sample(system))
    {
        CHECK(sample.position == Vector3{});
        CHECK(sample.direction == Vector3{0.0f, 0.0f, 1.0f});
    }
}

TEST_CASE("ParticleShape: sampling does not allocate")
{
    ParticleRandom random(1, ParticleRandomItem::Shape);
    for (const ParticleShapeType type : SHAPES)
    {
        const ParticleSystem system = MakeShape(type);
        float sum = 0.0f;
        const uint64_t before = SDEngine::Tests::GetThreadAllocationCount();
        for (int i = 0; i < 100; ++i)
        {
            sum += SampleParticleShape(system, random).direction.z;
        }
        const uint64_t after = SDEngine::Tests::GetThreadAllocationCount();
        CHECK(after - before == 0);
        CHECK(std::isfinite(sum));
    }
}
