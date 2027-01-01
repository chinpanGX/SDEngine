#include <cmath>
#include <initializer_list>
#include <limits>
#include <string>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Common/TestData.h"
#include "Common/TestFiles.h"
#include "Core/Guid.h"
#include "Core/MinMaxCurve.h"
#include "Core/Reflection/TypeRegistry.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/Particles/ParticleLimits.h"
#include "Scene/Particles/ParticleSystem.h"
#include "Scene/Particles/ParticleSystemRenderer.h"
#include "Scene/Scene.h"
#include "Scene/SceneLoader.h"

using namespace SDEngine;
using namespace SDEngine::Scene;

namespace
{
    const ComponentTypeInfo& Info(const char* name)
    {
        const auto info = TypeRegistry::Get().FindComponent(name);
        REQUIRE_MESSAGE(info.has_value(), name);
        return info->get();
    }

    const FieldInfo& Field(const ComponentTypeInfo& info, const char* name)
    {
        const auto field = info.FindField(name);
        REQUIRE_MESSAGE(field.has_value(), name);
        return field->get();
    }

    const FieldInfo& BurstField(const char* name)
    {
        const auto info = TypeRegistry::Get().FindStruct("ParticleBurst");
        REQUIRE(info.has_value());
        const auto field = info->get().FindField(name);
        REQUIRE_MESSAGE(field.has_value(), name);
        return field->get();
    }

    struct NamedLimit
    {
        const char* name;
        ParticleLimit limit;
    };

    // 下限か上限のある定数。
    const std::vector<NamedLimit> BOUNDED_LIMITS = {
        {"Duration", PARTICLE_DURATION},
        {"Start Lifetime", PARTICLE_START_LIFETIME},
        {"Simulation Speed", PARTICLE_SIMULATION_SPEED},
        {"Rate over Time", PARTICLE_RATE_OVER_TIME},
        {"Shape Radius", PARTICLE_SHAPE_RADIUS},
        {"Shape Radius Thickness", PARTICLE_SHAPE_RADIUS_THICKNESS},
        {"Shape Angle", PARTICLE_SHAPE_ANGLE},
        {"Shape Arc", PARTICLE_SHAPE_ARC},
        {"Burst Time", PARTICLE_BURST_TIME},
        {"Burst Count", PARTICLE_BURST_COUNT},
        {"Burst Interval", PARTICLE_BURST_INTERVAL},
        {"Burst Probability", PARTICLE_BURST_PROBABILITY},
        {"Start Delay", PARTICLE_START_DELAY},
        {"Texture Sheet Frame over Time", PARTICLE_TEXTURE_SHEET_FRAME_OVER_TIME},
        {"Texture Sheet Start Frame", PARTICLE_TEXTURE_SHEET_START_FRAME},
        {"Limit Velocity Speed", PARTICLE_LIMIT_VELOCITY_SPEED},
        {"Limit Velocity Dampen", PARTICLE_LIMIT_VELOCITY_DAMPEN},
        {"Limit Velocity Drag", PARTICLE_LIMIT_VELOCITY_DRAG},
        {"Noise Frequency", PARTICLE_NOISE_FREQUENCY},
    };

    // 範囲の無い定数。
    const std::vector<NamedLimit> UNBOUNDED_LIMITS = {
        {"Start Speed", PARTICLE_START_SPEED},
        {"Start Size", PARTICLE_START_SIZE},
        {"Start Rotation", PARTICLE_START_ROTATION},
        {"Gravity Modifier", PARTICLE_GRAVITY_MODIFIER},
        {"Rate over Distance", PARTICLE_RATE_OVER_DISTANCE},
        {"Shape Position", PARTICLE_SHAPE_POSITION},
        {"Shape Rotation", PARTICLE_SHAPE_ROTATION},
        {"Shape Scale", PARTICLE_SHAPE_SCALE},
        {"Size over Lifetime", PARTICLE_SIZE_OVER_LIFETIME},
        {"Rotation over Lifetime", PARTICLE_ROTATION_OVER_LIFETIME},
        {"Velocity over Lifetime", PARTICLE_VELOCITY_OVER_LIFETIME},
        {"Force over Lifetime", PARTICLE_FORCE_OVER_LIFETIME},
        {"Noise Strength", PARTICLE_NOISE_STRENGTH},
        {"Min Particle Size", PARTICLE_MIN_SIZE},
        {"Max Particle Size", PARTICLE_MAX_SIZE},
        {"Speed Scale", PARTICLE_SPEED_SCALE},
        {"Length Scale", PARTICLE_LENGTH_SCALE},
    };

    Curve K1()
    {
        return {.keys = {{0.0f, 0.25f, 0.0f, 1.0f}, {1.0f, 0.75f, 1.0f, 0.0f}}};
    }

    Curve K2()
    {
        return {.keys = {{0.0f, 1.0f, 0.0f, 0.0f}, {1.0f, 0.5f, 0.0f, 0.0f}}};
    }

    // C# の ParticleSystemSceneTests が all_fields.scene に書いた値。変えるときは、両方を直す。
    ParticleSystem ExpectedSystem()
    {
        ParticleSystem system;
        system.enabled = false;
        system.duration = 3.0f;
        system.looping = false;
        system.prewarm = true;
        system.start_delay = {.min_max_state = MinMaxCurveMode::TwoConstants, .scalar = 0.5f, .min_scalar = 0.25f};
        system.start_lifetime = {.scalar = 2.0f};
        system.start_speed = {.min_max_state = MinMaxCurveMode::Curve, .scalar = 8.0f, .max_curve = K1()};
        system.start_size = {
            .min_max_state = MinMaxCurveMode::TwoCurves, .scalar = 3.0f, .max_curve = K1(), .min_curve = K2()};
        system.start_rotation = {.scalar = 90.0f};
        system.start_color = {.min_max_state = MinMaxGradientMode::TwoColors,
                              .max_color = {1.0f, 0.5f, 0.25f, 0.75f},
                              .min_color = {0.25f, 0.5f, 1.0f, 0.5f}};
        system.gravity_modifier = {.scalar = 0.5f};
        system.simulation_space = ParticleSimulationSpace::World;
        system.simulation_speed = 2.0f;
        system.delta_time = ParticleDeltaTime::Unscaled;
        system.scaling_mode = ParticleScalingMode::Hierarchy;
        system.play_on_awake = false;
        system.max_particles = 250;
        system.stop_action = ParticleStopAction::Destroy;
        system.auto_random_seed = false;
        system.random_seed = 12345;
        system.emission_enabled = false;
        system.rate_over_time = {.scalar = 30.0f};
        system.rate_over_distance = {.scalar = 4.0f};
        system.bursts = {
            {.time = 0.25f,
             .count = {.min_max_state = MinMaxCurveMode::TwoConstants, .scalar = 20.0f, .min_scalar = 10.0f},
             .cycles = 3,
             .interval = 0.5f,
             .probability = 0.75f},
            {.time = 1.5f, .count = {.scalar = 7.0f}, .cycles = 0, .interval = 0.125f, .probability = 0.25f},
        };
        system.shape_enabled = false;
        system.shape_type = ParticleShapeType::Box;
        system.shape_angle = 40.0f;
        system.shape_radius = 2.5f;
        system.shape_radius_thickness = 0.5f;
        system.shape_arc = 180.0f;
        system.shape_position = {1.0f, 2.0f, 3.0f};
        system.shape_rotation = {10.0f, 20.0f, 30.0f};
        system.shape_scale = {2.0f, 3.0f, 4.0f};
        system.color_over_lifetime_enabled = true;
        system.color_over_lifetime = {
            .min_max_state = MinMaxGradientMode::TwoGradients,
            .max_gradient = {.mode = GradientMode::Fixed,
                             .color_keys = {{0.0f, {1.0f, 0.0f, 0.0f, 1.0f}}, {1.0f, {0.0f, 0.0f, 1.0f, 1.0f}}},
                             .alpha_keys = {{0.0f, 1.0f}, {1.0f, 0.5f}}},
            .min_gradient = {.mode = GradientMode::Blend,
                             .color_keys = {{0.0f, {0.0f, 1.0f, 0.0f, 1.0f}}, {1.0f, {1.0f, 1.0f, 0.0f, 1.0f}}},
                             .alpha_keys = {{0.0f, 0.25f}, {1.0f, 1.0f}}}};
        system.size_over_lifetime_enabled = true;
        system.size_over_lifetime = {
            .min_max_state = MinMaxCurveMode::TwoConstants, .scalar = 2.0f, .min_scalar = 0.5f};
        system.rotation_over_lifetime_enabled = true;
        system.rotation_over_lifetime = {.scalar = 180.0f};
        system.texture_sheet_animation_enabled = true;
        system.texture_sheet_tiles_x = 4;
        system.texture_sheet_tiles_y = 2;
        system.texture_sheet_frame_over_time = {
            .min_max_state = MinMaxCurveMode::TwoConstants, .scalar = 0.75f, .min_scalar = 0.25f};
        system.texture_sheet_start_frame = {.scalar = 0.5f};
        system.texture_sheet_cycles = 3;
        system.velocity_over_lifetime_enabled = true;
        system.velocity_over_lifetime_x = {.scalar = 1.5f};
        system.velocity_over_lifetime_y = {.scalar = -2.0f};
        system.velocity_over_lifetime_z = {.scalar = 0.25f};
        system.velocity_over_lifetime_space = ParticleSimulationSpace::World;
        system.force_over_lifetime_enabled = true;
        system.force_over_lifetime_x = {
            .min_max_state = MinMaxCurveMode::TwoConstants, .scalar = 3.0f, .min_scalar = -3.0f};
        system.force_over_lifetime_y = {
            .min_max_state = MinMaxCurveMode::TwoConstants, .scalar = 4.0f, .min_scalar = 1.0f};
        system.force_over_lifetime_z = {
            .min_max_state = MinMaxCurveMode::TwoConstants, .scalar = 5.0f, .min_scalar = 2.0f};
        system.force_over_lifetime_space = ParticleSimulationSpace::World;
        system.force_over_lifetime_randomized = true;
        system.limit_velocity_over_lifetime_enabled = true;
        system.limit_velocity_speed = {.scalar = 6.0f};
        system.limit_velocity_dampen = 0.5f;
        system.limit_velocity_drag = {.scalar = 0.75f};
        system.limit_velocity_multiply_drag_by_size = false;
        system.limit_velocity_multiply_drag_by_velocity = false;
        system.noise_enabled = true;
        system.noise_strength = {.scalar = 2.5f};
        system.noise_frequency = 0.75f;
        system.noise_octaves = 3;
        system.noise_damping = false;
        system.collision_enabled = true;
        system.collision_type = ParticleCollisionType::World;
        system.collision_planes = {{*SDEngine::Guid::Parse("0123456789abcdef0123456789abcdef")}};
        system.collision_dampen = {.scalar = 0.25f};
        system.collision_bounce = {.min_max_state = MinMaxCurveMode::TwoConstants, .scalar = 0.75f, .min_scalar = 0.5f};
        system.collision_lifetime_loss = {.scalar = 0.125f};
        system.collision_radius_scale = 0.5f;
        system.collision_collides_with.bits = 0x105u;
        system.collision_send_messages = true;
        system.sub_emitters_enabled = true;
        system.sub_emitters = {
            {.system = {*SDEngine::Guid::Parse("0123456789abcdef0123456789abcdef")},
             .type = ParticleSubEmitterType::Death,
             .inherit_color = true,
             .inherit_rotation = true,
             .emit_probability = 0.25f},
            {.type = ParticleSubEmitterType::Collision, .inherit_size = true, .inherit_lifetime = true},
        };
        return system;
    }

    // 色の変化の色の点の a は使わないので、比べる前にそろえる。
    void IgnoreColorKeyAlpha(ParticleSystem& system)
    {
        for (Gradient* gradient : {&system.start_color.max_gradient, &system.start_color.min_gradient,
                                   &system.color_over_lifetime.max_gradient, &system.color_over_lifetime.min_gradient})
        {
            for (GradientColorKey& key : gradient->color_keys)
            {
                key.color.a = 1.0f;
            }
        }
    }
}

TEST_CASE("ParticleSystem: defaults match Unity")
{
    const ParticleSystem system;
    CHECK(system.enabled);
    CHECK(system.duration == 5.0f);
    CHECK(system.looping);
    CHECK_FALSE(system.prewarm);
    CHECK(system.start_delay == MinMaxCurve{});
    CHECK(system.start_lifetime == MinMaxCurve{.scalar = 5.0f});
    CHECK(system.start_speed == MinMaxCurve{.scalar = 5.0f});
    CHECK(system.start_size == MinMaxCurve{.scalar = 1.0f});
    CHECK(system.start_rotation == MinMaxCurve{});
    CHECK(system.start_color == MinMaxGradient{});
    CHECK(system.start_color.max_color == Color{1.0f, 1.0f, 1.0f, 1.0f});
    CHECK(system.gravity_modifier == MinMaxCurve{});
    CHECK(system.simulation_space == ParticleSimulationSpace::Local);
    CHECK(system.simulation_speed == 1.0f);
    CHECK(system.delta_time == ParticleDeltaTime::Scaled);
    CHECK(system.scaling_mode == ParticleScalingMode::Local);
    CHECK(system.play_on_awake);
    CHECK(system.max_particles == 1000);
    CHECK(system.stop_action == ParticleStopAction::None);
    CHECK(system.auto_random_seed);
    CHECK(system.random_seed == 0);

    CHECK(system.rate_over_time == MinMaxCurve{.scalar = 10.0f});
    CHECK(system.rate_over_distance == MinMaxCurve{});
    CHECK(system.bursts.empty());

    CHECK(system.shape_type == ParticleShapeType::Cone);
    CHECK(system.shape_angle == 25.0f);
    CHECK(system.shape_radius == 1.0f);
    CHECK(system.shape_radius_thickness == 1.0f);
    CHECK(system.shape_arc == 360.0f);
    CHECK(system.shape_position == Vector3{});
    CHECK(system.shape_rotation == Vector3{});
    CHECK(system.shape_scale == Vector3{1.0f, 1.0f, 1.0f});

    // 白の色の変化。
    CHECK(system.color_over_lifetime.min_max_state == MinMaxGradientMode::Gradient);
    const Color white{1.0f, 1.0f, 1.0f, 1.0f};
    CHECK(system.color_over_lifetime.max_gradient.mode == GradientMode::Blend);
    CHECK(system.color_over_lifetime.max_gradient.color_keys ==
          std::vector<GradientColorKey>{{0.0f, white}, {1.0f, white}});
    CHECK(system.color_over_lifetime.max_gradient.alpha_keys ==
          std::vector<GradientAlphaKey>{{0.0f, 1.0f}, {1.0f, 1.0f}});
    // 倍率 1 の、0 から 1 への直線。
    CHECK(system.size_over_lifetime.min_max_state == MinMaxCurveMode::Curve);
    CHECK(system.size_over_lifetime.scalar == 1.0f);
    CHECK(system.size_over_lifetime.max_curve.keys ==
          std::vector<CurveKey>{{0.0f, 0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 0.0f}});
    CHECK(system.rotation_over_lifetime == MinMaxCurve{.scalar = 45.0f});
    CHECK(system.texture_sheet_tiles_x == 1);
    CHECK(system.texture_sheet_tiles_y == 1);
    CHECK(system.texture_sheet_frame_over_time.min_max_state == MinMaxCurveMode::Curve);
    CHECK(system.texture_sheet_frame_over_time.scalar == 0.9999f);
    CHECK(system.texture_sheet_frame_over_time.max_curve == system.size_over_lifetime.max_curve);
    CHECK(system.texture_sheet_start_frame == MinMaxCurve{});
    CHECK(system.texture_sheet_cycles == 1);
    CHECK(system.velocity_over_lifetime_x == MinMaxCurve{});
    CHECK(system.velocity_over_lifetime_y == MinMaxCurve{});
    CHECK(system.velocity_over_lifetime_z == MinMaxCurve{});
    CHECK(system.velocity_over_lifetime_space == ParticleSimulationSpace::Local);
    CHECK(system.force_over_lifetime_x == MinMaxCurve{});
    CHECK(system.force_over_lifetime_y == MinMaxCurve{});
    CHECK(system.force_over_lifetime_z == MinMaxCurve{});
    CHECK(system.force_over_lifetime_space == ParticleSimulationSpace::Local);
    CHECK_FALSE(system.force_over_lifetime_randomized);
    CHECK(system.limit_velocity_speed == MinMaxCurve{.scalar = 1.0f});
    CHECK(system.limit_velocity_dampen == 0.0f);
    CHECK(system.limit_velocity_drag == MinMaxCurve{});
    CHECK(system.limit_velocity_multiply_drag_by_size);
    CHECK(system.limit_velocity_multiply_drag_by_velocity);
    CHECK(system.noise_strength == MinMaxCurve{.scalar = 1.0f});
    CHECK(system.noise_frequency == 0.5f);
    CHECK(system.noise_octaves == 1);
    CHECK(system.noise_damping);
    CHECK_FALSE(system.collision_enabled);
    CHECK(system.collision_type == ParticleCollisionType::Planes);
    CHECK(system.collision_planes.empty());
    CHECK(system.collision_dampen == MinMaxCurve{});
    CHECK(system.collision_bounce == MinMaxCurve{.scalar = 1.0f});
    CHECK(system.collision_lifetime_loss == MinMaxCurve{});
    CHECK(system.collision_radius_scale == 1.0f);
    CHECK(system.collision_collides_with.bits == 0xFFFFFFFFu);
    CHECK_FALSE(system.collision_send_messages);

    const ParticleBurst burst;
    CHECK(burst.time == 0.0f);
    CHECK(burst.count == MinMaxCurve{.scalar = 30.0f});
    CHECK(burst.cycles == 1);
    CHECK(burst.interval == 0.01f);
    CHECK(burst.probability == 1.0f);

    const ParticleSystemRenderer renderer;
    CHECK(renderer.enabled);
    CHECK(renderer.material == AssetRef{});
    CHECK(renderer.sort_mode == ParticleSortMode::None);
    CHECK(renderer.min_particle_size == 0.0f);
    CHECK(renderer.max_particle_size == 0.5f);
    CHECK(renderer.render_mode == ParticleRenderMode::Billboard);
    CHECK(renderer.render_alignment == ParticleRenderAlignment::View);
    CHECK(renderer.speed_scale == 0.0f);
    CHECK(renderer.length_scale == 2.0f);
    CHECK(renderer.mesh == AssetRef{});

    // ファイルの番号は、Unity と同じ。
    CHECK(static_cast<int32_t>(ParticleRenderMode::Billboard) == 0);
    CHECK(static_cast<int32_t>(ParticleRenderMode::Stretch) == 1);
    CHECK(static_cast<int32_t>(ParticleRenderMode::HorizontalBillboard) == 2);
    CHECK(static_cast<int32_t>(ParticleRenderMode::VerticalBillboard) == 3);
    CHECK(static_cast<int32_t>(ParticleRenderMode::Mesh) == 4);
    CHECK(static_cast<int32_t>(ParticleRenderAlignment::View) == 0);
    CHECK(static_cast<int32_t>(ParticleRenderAlignment::World) == 1);
    CHECK(static_cast<int32_t>(ParticleRenderAlignment::Local) == 2);
    CHECK(static_cast<int32_t>(ParticleRenderAlignment::Facing) == 3);
    CHECK(static_cast<int32_t>(ParticleRenderAlignment::Velocity) == 4);
    CHECK(static_cast<int32_t>(ParticleShapeType::Sphere) == 0);
    CHECK(static_cast<int32_t>(ParticleShapeType::Hemisphere) == 2);
    CHECK(static_cast<int32_t>(ParticleShapeType::Cone) == 4);
    CHECK(static_cast<int32_t>(ParticleShapeType::Box) == 5);
    CHECK(static_cast<int32_t>(ParticleShapeType::Circle) == 10);
    CHECK(static_cast<int32_t>(ParticleShapeType::Edge) == 12);
    CHECK(static_cast<int32_t>(ParticleScalingMode::Local) == 1);
    CHECK(static_cast<int32_t>(ParticleStopAction::Destroy) == 2);
    CHECK(static_cast<int32_t>(ParticleCollisionType::Planes) == 0);
    CHECK(static_cast<int32_t>(ParticleCollisionType::World) == 1);
    CHECK(static_cast<int32_t>(ParticleSortMode::YoungestInFront) == 3);
}

TEST_CASE("ParticleSystem: only emission and shape start enabled")
{
    const ParticleSystem system;
    CHECK(system.emission_enabled);
    CHECK(system.shape_enabled);
    CHECK_FALSE(system.color_over_lifetime_enabled);
    CHECK_FALSE(system.size_over_lifetime_enabled);
    CHECK_FALSE(system.rotation_over_lifetime_enabled);
    CHECK_FALSE(system.texture_sheet_animation_enabled);
    CHECK_FALSE(system.velocity_over_lifetime_enabled);
    CHECK_FALSE(system.force_over_lifetime_enabled);
    CHECK_FALSE(system.limit_velocity_over_lifetime_enabled);
    CHECK_FALSE(system.noise_enabled);
}

TEST_CASE("ParticleLimits: small values are clamped")
{
    CHECK(LimitParticleValue(-1.0f, PARTICLE_DURATION) == 0.05f);
    CHECK(LimitParticleValue(0.05f, PARTICLE_DURATION) == 0.05f);
    CHECK(LimitParticleValue(0.06f, PARTICLE_DURATION) == 0.06f);
    CHECK(LimitParticleValue(-1.0f, PARTICLE_START_LIFETIME) == 0.0001f);
    CHECK(LimitParticleValue(-1.0f, PARTICLE_SIMULATION_SPEED) == 0.0f);
    CHECK(LimitParticleValue(-1.0f, PARTICLE_RATE_OVER_TIME) == 0.0f);
    CHECK(LimitParticleValue(0.0f, PARTICLE_SHAPE_RADIUS) == 0.0001f);
    CHECK(LimitParticleValue(-1.0f, PARTICLE_BURST_TIME) == 0.0f);
    CHECK(LimitParticleValue(-1.0f, PARTICLE_BURST_COUNT) == 0.0f);
    CHECK(LimitParticleValue(0.0f, PARTICLE_BURST_INTERVAL) == 0.01f);
    CHECK(LimitParticleValue(-1.0f, PARTICLE_START_DELAY) == 0.0f);
    CHECK(LimitParticleValue(-1.0f, PARTICLE_TEXTURE_SHEET_FRAME_OVER_TIME) == 0.0f);
    CHECK(LimitParticleValue(1.9999f, PARTICLE_TEXTURE_SHEET_FRAME_OVER_TIME) == 0.9999f);
    CHECK(LimitParticleValue(-1.0f, PARTICLE_TEXTURE_SHEET_START_FRAME) == 0.0f);
    CHECK(LimitParticleValue(1.9999f, PARTICLE_TEXTURE_SHEET_START_FRAME) == 0.9999f);
    CHECK(LimitParticleValue(-1.0f, PARTICLE_LIMIT_VELOCITY_SPEED) == 0.0f);
    CHECK(LimitParticleValue(1.5f, PARTICLE_LIMIT_VELOCITY_SPEED) == 1.5f);
    CHECK(LimitParticleValue(-1.0f, PARTICLE_LIMIT_VELOCITY_DAMPEN) == 0.0f);
    CHECK(LimitParticleValue(1.5f, PARTICLE_LIMIT_VELOCITY_DAMPEN) == 1.0f);
    CHECK(LimitParticleValue(-1.0f, PARTICLE_LIMIT_VELOCITY_DRAG) == 0.0f);
    CHECK(LimitParticleValue(1.5f, PARTICLE_LIMIT_VELOCITY_DRAG) == 1.5f);
    CHECK(LimitParticleValue(0.0f, PARTICLE_NOISE_FREQUENCY) == 0.0001f);
    CHECK(LimitParticleValue(-1.0f, PARTICLE_NOISE_FREQUENCY) == 0.0001f);

    CHECK(LimitParticleValue(-1.0f, PARTICLE_SHAPE_ANGLE) == 0.0f);
    CHECK(LimitParticleValue(0.0f, PARTICLE_SHAPE_ANGLE) == 0.0f);
    CHECK(LimitParticleValue(45.0f, PARTICLE_SHAPE_ANGLE) == 45.0f);
    CHECK(LimitParticleValue(90.0f, PARTICLE_SHAPE_ANGLE) == 90.0f);
    CHECK(LimitParticleValue(91.0f, PARTICLE_SHAPE_ANGLE) == 90.0f);
    CHECK(LimitParticleValue(361.0f, PARTICLE_SHAPE_ARC) == 360.0f);
    CHECK(LimitParticleValue(1.5f, PARTICLE_SHAPE_RADIUS_THICKNESS) == 1.0f);
    CHECK(LimitParticleValue(1.5f, PARTICLE_BURST_PROBABILITY) == 1.0f);
    CHECK(LimitParticleValue(100000.0f, PARTICLE_DURATION) == 100000.0f);
    CHECK(LimitParticleValue(100001.0f, PARTICLE_DURATION) == 100000.0f);
    CHECK(LimitParticleValue(10000000.0f, PARTICLE_RATE_OVER_TIME) == 10000000.0f);
    CHECK(LimitParticleValue(10000001.0f, PARTICLE_RATE_OVER_TIME) == 10000000.0f);
    CHECK(LimitParticleValue(std::numeric_limits<float>::max(), PARTICLE_RATE_OVER_TIME) == 10000000.0f);

    // どの定数も、端の外は端の値、端と端の内はそのまま。
    const float unlimited_min = std::numeric_limits<float>::lowest();
    const float unlimited_max = std::numeric_limits<float>::max();
    for (const NamedLimit& item : BOUNDED_LIMITS)
    {
        CAPTURE(item.name);
        const ParticleLimit& limit = item.limit;
        REQUIRE((limit.min != unlimited_min || limit.max != unlimited_max));
        if (limit.min != unlimited_min)
        {
            CHECK(LimitParticleValue(limit.min - 1.0f, limit) == limit.min);
            CHECK(LimitParticleValue(limit.min, limit) == limit.min);
            CHECK(LimitParticleValue(limit.min + 0.5f, limit) == limit.min + 0.5f);
        }
        if (limit.max != unlimited_max)
        {
            CHECK(LimitParticleValue(limit.max + 1.0f, limit) == limit.max);
            CHECK(LimitParticleValue(limit.max, limit) == limit.max);
            CHECK(LimitParticleValue(limit.max - 0.5f, limit) == limit.max - 0.5f);
        }
    }
}

TEST_CASE("ParticleLimits: counts are clamped")
{
    CHECK(LimitParticleCount(-1) == 0);
    CHECK(LimitParticleCount(0) == 0);
    CHECK(LimitParticleCount(1000) == 1000);

    CHECK(LimitTextureSheetTiles(-1) == 1);
    CHECK(LimitTextureSheetTiles(0) == 1);
    CHECK(LimitTextureSheetTiles(1) == 1);
    CHECK(LimitTextureSheetTiles(511) == 511);
    CHECK(LimitTextureSheetTiles(512) == 511);
    CHECK(LimitTextureSheetTiles(1000) == 511);

    CHECK(LimitNoiseOctaves(-1) == 1);
    CHECK(LimitNoiseOctaves(0) == 1);
    CHECK(LimitNoiseOctaves(1) == 1);
    CHECK(LimitNoiseOctaves(4) == 4);
    CHECK(LimitNoiseOctaves(5) == 4);
    CHECK(LimitNoiseOctaves(9) == 4);
}

TEST_CASE("ParticleLimits: values without a limit are kept")
{
    for (const NamedLimit& item : UNBOUNDED_LIMITS)
    {
        CAPTURE(item.name);
        CHECK(LimitParticleValue(-1000.0f, item.limit) == -1000.0f);
        CHECK(LimitParticleValue(1000.0f, item.limit) == 1000.0f);
    }
}

TEST_CASE("ParticleLimits: a curve is clamped after evaluation")
{
    ParticleSystem system;
    system.start_lifetime = {.min_max_state = MinMaxCurveMode::TwoConstants, .scalar = 3.0f, .min_scalar = -1.0f};
    const ComponentTypeInfo& info = Info("ParticleSystem");
    const nlohmann::json before = info.ToJson(&system);

    CHECK(LimitParticleValue(EvaluateMinMaxCurve(system.start_lifetime, 0.0f, 0.0f), PARTICLE_START_LIFETIME) ==
          0.0001f);
    CHECK(LimitParticleValue(EvaluateMinMaxCurve(system.start_lifetime, 0.0f, 0.5f), PARTICLE_START_LIFETIME) == 1.0f);

    CHECK(info.ToJson(&system) == before);
    CHECK(system.start_lifetime.min_scalar == -1.0f);
}

TEST_CASE("ParticleLimits: invalid numbers use the default")
{
    std::vector<NamedLimit> all = BOUNDED_LIMITS;
    all.insert(all.end(), UNBOUNDED_LIMITS.begin(), UNBOUNDED_LIMITS.end());
    CHECK(all.size() == 36);
    for (const NamedLimit& item : all)
    {
        CAPTURE(item.name);
        for (const float value : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(),
                                  -std::numeric_limits<float>::infinity()})
        {
            CHECK(LimitParticleValue(value, item.limit) == item.limit.default_value);
        }
    }
}

TEST_CASE("ParticleLimits: defaults match the components")
{
    const ParticleSystem system;
    const ParticleBurst burst;
    const ParticleSystemRenderer renderer;
    CHECK(PARTICLE_DURATION.default_value == system.duration);
    CHECK(PARTICLE_START_LIFETIME.default_value == system.start_lifetime.scalar);
    CHECK(PARTICLE_SIMULATION_SPEED.default_value == system.simulation_speed);
    CHECK(PARTICLE_RATE_OVER_TIME.default_value == system.rate_over_time.scalar);
    CHECK(PARTICLE_SHAPE_RADIUS.default_value == system.shape_radius);
    CHECK(PARTICLE_SHAPE_RADIUS_THICKNESS.default_value == system.shape_radius_thickness);
    CHECK(PARTICLE_SHAPE_ANGLE.default_value == system.shape_angle);
    CHECK(PARTICLE_SHAPE_ARC.default_value == system.shape_arc);
    CHECK(PARTICLE_BURST_TIME.default_value == burst.time);
    CHECK(PARTICLE_BURST_COUNT.default_value == burst.count.scalar);
    CHECK(PARTICLE_BURST_INTERVAL.default_value == burst.interval);
    CHECK(PARTICLE_BURST_PROBABILITY.default_value == burst.probability);
    CHECK(PARTICLE_START_DELAY.default_value == system.start_delay.scalar);
    CHECK(PARTICLE_START_SPEED.default_value == system.start_speed.scalar);
    CHECK(PARTICLE_START_SIZE.default_value == system.start_size.scalar);
    CHECK(PARTICLE_START_ROTATION.default_value == system.start_rotation.scalar);
    CHECK(PARTICLE_GRAVITY_MODIFIER.default_value == system.gravity_modifier.scalar);
    CHECK(PARTICLE_RATE_OVER_DISTANCE.default_value == system.rate_over_distance.scalar);
    const auto all = [](float value) { return Vector3{value, value, value}; };
    CHECK(all(PARTICLE_SHAPE_POSITION.default_value) == system.shape_position);
    CHECK(all(PARTICLE_SHAPE_ROTATION.default_value) == system.shape_rotation);
    CHECK(all(PARTICLE_SHAPE_SCALE.default_value) == system.shape_scale);
    CHECK(PARTICLE_SIZE_OVER_LIFETIME.default_value == system.size_over_lifetime.scalar);
    CHECK(PARTICLE_ROTATION_OVER_LIFETIME.default_value == system.rotation_over_lifetime.scalar);
    CHECK(PARTICLE_TEXTURE_SHEET_FRAME_OVER_TIME.default_value == system.texture_sheet_frame_over_time.scalar);
    CHECK(PARTICLE_TEXTURE_SHEET_START_FRAME.default_value == system.texture_sheet_start_frame.scalar);
    CHECK(PARTICLE_VELOCITY_OVER_LIFETIME.default_value == system.velocity_over_lifetime_x.scalar);
    CHECK(PARTICLE_FORCE_OVER_LIFETIME.default_value == system.force_over_lifetime_x.scalar);
    CHECK(PARTICLE_LIMIT_VELOCITY_SPEED.default_value == system.limit_velocity_speed.scalar);
    CHECK(PARTICLE_LIMIT_VELOCITY_DAMPEN.default_value == system.limit_velocity_dampen);
    CHECK(PARTICLE_LIMIT_VELOCITY_DRAG.default_value == system.limit_velocity_drag.scalar);
    CHECK(PARTICLE_NOISE_STRENGTH.default_value == system.noise_strength.scalar);
    CHECK(PARTICLE_NOISE_FREQUENCY.default_value == system.noise_frequency);
    CHECK(PARTICLE_COLLISION_DAMPEN.default_value == system.collision_dampen.scalar);
    CHECK(PARTICLE_COLLISION_BOUNCE.default_value == system.collision_bounce.scalar);
    CHECK(PARTICLE_COLLISION_LIFETIME_LOSS.default_value == system.collision_lifetime_loss.scalar);
    CHECK(PARTICLE_COLLISION_RADIUS_SCALE.default_value == system.collision_radius_scale);
    CHECK(PARTICLE_MIN_SIZE.default_value == renderer.min_particle_size);
    CHECK(PARTICLE_MAX_SIZE.default_value == renderer.max_particle_size);
    CHECK(PARTICLE_SPEED_SCALE.default_value == renderer.speed_scale);
    CHECK(PARTICLE_LENGTH_SCALE.default_value == renderer.length_scale);
}

TEST_CASE("ParticleSystem: fields are registered with their options")
{
    const ComponentTypeInfo& system = Info("ParticleSystem");
    const ComponentTypeInfo& renderer = Info("ParticleSystemRenderer");
    CHECK(system.category == "Effects");
    CHECK(renderer.category == "Effects");
    CHECK(system.class_id == 198);
    CHECK(renderer.class_id == 199);
    // 項目は、構造体の宣言の順に全部ある。
    CHECK(system.fields.size() == 78);
    CHECK(system.fields.front().name == "enabled");
    CHECK(system.fields.back().name == "subEmitters");
    CHECK(renderer.fields.size() == 10);

    CHECK(Field(system, "collisionRadiusScale").meta.min == 0.0001f);
    for (const auto& [name, type] : {std::pair{"collisionPlanes", "Planes"}, {"collisionCollidesWith", "World"}})
    {
        const FieldInfo& field = Field(system, name);
        REQUIRE(field.visible_if.has_value());
        CHECK(field.visible_if->op == FieldCondition::Operator::Equal);
        CHECK(field.visible_if->field == "collisionType");
        CHECK(field.visible_if->GetValue() == type);
    }
    CHECK(Field(system, "duration").meta.min == 0.05f);
    CHECK(Field(system, "simulationSpeed").meta.min == 0.0f);
    CHECK(Field(system, "maxParticles").meta.min == 0.0f);
    const FieldInfo& seed = Field(system, "randomSeed");
    REQUIRE(seed.visible_if.has_value());
    CHECK(seed.visible_if->op == FieldCondition::Operator::Equal);
    CHECK(seed.visible_if->field == "autoRandomSeed");
    CHECK(seed.visible_if->GetValue() == false);
    CHECK(Field(system, "shapeAngle").meta.range == FieldRange{0.0f, 90.0f});
    CHECK(Field(system, "shapeRadius").meta.min == 0.0001f);
    CHECK(Field(system, "shapeRadiusThickness").meta.range == FieldRange{0.0f, 1.0f});
    CHECK(Field(system, "shapeArc").meta.range == FieldRange{0.0f, 360.0f});
    CHECK(Field(system, "textureSheetTilesX").meta.range == FieldRange{1.0f, 511.0f});
    CHECK(Field(system, "textureSheetTilesY").meta.range == FieldRange{1.0f, 511.0f});
    CHECK(Field(system, "textureSheetCycles").meta.min == 0.0f);
    CHECK(Field(system, "limitVelocityDampen").meta.range == FieldRange{0.0f, 1.0f});
    CHECK(Field(system, "noiseFrequency").meta.min == 0.0001f);
    CHECK(Field(system, "noiseOctaves").meta.range == FieldRange{1.0f, 4.0f});
    // 構造体の欄には効かないので、付けない。
    CHECK_FALSE(Field(system, "startLifetime").meta.min.has_value());

    CHECK(Field(system, "simulationSpace").enum_name == "ParticleSimulationSpace");
    CHECK(Field(system, "deltaTime").enum_name == "ParticleDeltaTime");
    CHECK(Field(system, "scalingMode").enum_name == "ParticleScalingMode");
    CHECK(Field(system, "stopAction").enum_name == "ParticleStopAction");
    CHECK(Field(system, "shapeType").enum_name == "ParticleShapeType");
    CHECK(Field(renderer, "sortMode").enum_name == "ParticleSortMode");
    const FieldInfo& bursts = Field(system, "bursts");
    CHECK(bursts.type == FieldType::List);
    REQUIRE(bursts.element != nullptr);
    CHECK(bursts.element->struct_name == "ParticleBurst");

    CHECK(BurstField("time").meta.min == 0.0f);
    CHECK(BurstField("cycles").meta.min == 0.0f);
    CHECK(BurstField("interval").meta.min == 0.01f);
    CHECK(BurstField("probability").meta.range == FieldRange{0.0f, 1.0f});
    CHECK(BurstField("count").struct_name == "MinMaxCurve");

    const FieldInfo& material = Field(renderer, "material");
    REQUIRE(material.ref.has_value());
    CHECK(material.ref->asset_type == "Material");
    CHECK(Field(renderer, "renderMode").enum_name == "ParticleRenderMode");
    CHECK(Field(renderer, "renderAlignment").enum_name == "ParticleRenderAlignment");
    REQUIRE(Field(renderer, "mesh").ref.has_value());
    CHECK(Field(renderer, "mesh").ref->asset_type == "Mesh");
    for (const auto& [name, mode] : {std::pair{"speedScale", "Stretch"}, {"lengthScale", "Stretch"}, {"mesh", "Mesh"}})
    {
        CAPTURE(name);
        const FieldInfo& field = Field(renderer, name);
        REQUIRE(field.visible_if.has_value());
        CHECK(field.visible_if->op == FieldCondition::Operator::Equal);
        CHECK(field.visible_if->field == "renderMode");
        CHECK(field.visible_if->GetValue() == mode);
    }
    const FieldInfo& alignment = Field(renderer, "renderAlignment");
    REQUIRE(alignment.visible_if.has_value());
    CHECK(alignment.visible_if->op == FieldCondition::Operator::In);
    CHECK(alignment.visible_if->field == "renderMode");
    CHECK(alignment.visible_if->GetValue() == nlohmann::json::array({"Billboard", "Mesh"}));

    // 空でない曲線と色の変化の既定値も、型情報に書き出せる。
    CHECK(system.ToJson(&static_cast<const ParticleSystem&>(ParticleSystem{})) == [&]() {
        nlohmann::json defaults = nlohmann::json::object();
        for (const FieldInfo& field : system.fields)
        {
            defaults[field.name] = field.default_value();
        }
        return defaults;
    }());
    CHECK(Field(system, "sizeOverLifetime").default_value()["maxCurve"]["keys"].size() == 2);
    CHECK(Field(system, "colorOverLifetime").default_value()["minMaxState"] == "Gradient");
}

TEST_CASE("ParticleSystem: a scene written by C# is read")
{
    const std::string text = Tests::ReadAllBytes(Tests::TestDataPath("Particles/all_fields.scene"));
    REQUIRE_FALSE(text.empty());
    SDEngine::Scene::Scene scene;
    const auto loaded = LoadSceneYaml(scene, text);
    INFO((loaded.has_value() ? std::string() : loaded.error().message));
    REQUIRE(loaded.has_value());

    const ComponentTypeInfo& info = Info("ParticleSystem");
    size_t systems = 0;
    scene.ForEach<ParticleSystem>([&](Entity entity) {
        ++systems;
        ParticleSystem actual = entity.Get<ParticleSystem>();
        ParticleSystem expected = ExpectedSystem();
        IgnoreColorKeyAlpha(actual);
        IgnoreColorKeyAlpha(expected);
        for (const FieldInfo& field : info.fields)
        {
            CHECK_MESSAGE(field.read(&actual) == field.read(&expected), field.name);
        }
        REQUIRE(actual.bursts.size() == 2);
        CHECK(actual.bursts[0].count.min_scalar == 10.0f);
        CHECK(actual.bursts[1].cycles == 0);
        CHECK(actual.start_size.min_curve == K2());
        CHECK(actual.color_over_lifetime.max_gradient.mode == GradientMode::Fixed);

        REQUIRE(entity.Has<ParticleSystemRenderer>());
        const ParticleSystemRenderer& renderer = entity.Get<ParticleSystemRenderer>();
        CHECK_FALSE(renderer.enabled);
        CHECK(renderer.material.guid == Guid::Parse("22222222222222222222222222222222"));
        CHECK(renderer.material.file_id == 2100000);
        CHECK(renderer.sort_mode == ParticleSortMode::YoungestInFront);
        CHECK(renderer.min_particle_size == 0.125f);
        CHECK(renderer.max_particle_size == 0.75f);
        CHECK(renderer.render_mode == ParticleRenderMode::Mesh);
        CHECK(renderer.render_alignment == ParticleRenderAlignment::Velocity);
        CHECK(renderer.speed_scale == 0.25f);
        CHECK(renderer.length_scale == -3.0f);
        CHECK(renderer.mesh.guid == Guid::Parse("33333333333333333333333333333333"));
        CHECK(renderer.mesh.file_id == 4300000);
    });
    CHECK(systems == 1);
}
