#include "pch.h"
#include "Scene/Particles/ParticleSystem.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_ENUM(ParticleSimulationSpace, Local, World)
    SDENGINE_ENUM(ParticleDeltaTime, Scaled, Unscaled)
    SDENGINE_ENUM(ParticleScalingMode, Hierarchy, Local, Shape)
    SDENGINE_ENUM(ParticleStopAction, None, Disable, Destroy)
    SDENGINE_ENUM(ParticleShapeType, Sphere, Hemisphere, Cone, Box, Circle, Edge)
    SDENGINE_ENUM(ParticleCollisionType, Planes, World)
    SDENGINE_ENUM(ParticleSubEmitterType, Birth, Collision, Death)

    SDENGINE_STRUCT(ParticleBurst, SDENGINE_FIELD(time, .min = 0.0f), SDENGINE_FIELD(count),
                    SDENGINE_FIELD(cycles, .min = 0.0f), SDENGINE_FIELD(interval, .min = 0.01f),
                    SDENGINE_FIELD(probability, .range = FieldRange{0.0f, 1.0f}))

    SDENGINE_STRUCT(ParticleSubEmitter, SDENGINE_FIELD(system, .required_components = {"ParticleSystem"}),
                    SDENGINE_FIELD(type), SDENGINE_FIELD(inherit_color), SDENGINE_FIELD(inherit_size),
                    SDENGINE_FIELD(inherit_rotation), SDENGINE_FIELD(inherit_lifetime),
                    SDENGINE_FIELD(emit_probability, .range = FieldRange{0.0f, 1.0f}))

    // min と range は、Inspector で入力した値だけを止める。MinMaxCurve の項目には効かないので、付けない。
    SDENGINE_COMPONENT(
        ParticleSystem, "Effects", ClassId::ParticleSystem, SDENGINE_FIELD(enabled),
        SDENGINE_FIELD(duration, .min = 0.05f), SDENGINE_FIELD(looping), SDENGINE_FIELD(prewarm),
        SDENGINE_FIELD(start_delay), SDENGINE_FIELD(start_lifetime), SDENGINE_FIELD(start_speed),
        SDENGINE_FIELD(start_size), SDENGINE_FIELD(start_rotation), SDENGINE_FIELD(start_color),
        SDENGINE_FIELD(gravity_modifier), SDENGINE_FIELD(simulation_space),
        SDENGINE_FIELD(simulation_speed, .min = 0.0f), SDENGINE_FIELD(delta_time), SDENGINE_FIELD(scaling_mode),
        SDENGINE_FIELD(play_on_awake), SDENGINE_FIELD(max_particles, .min = 0.0f), SDENGINE_FIELD(stop_action),
        SDENGINE_FIELD(auto_random_seed),
        SDENGINE_FIELD(random_seed, .visible_if = FieldCondition::Equals("autoRandomSeed", false)),
        SDENGINE_FIELD(emission_enabled), SDENGINE_FIELD(rate_over_time), SDENGINE_FIELD(rate_over_distance),
        SDENGINE_FIELD(bursts), SDENGINE_FIELD(shape_enabled), SDENGINE_FIELD(shape_type),
        SDENGINE_FIELD(shape_angle, .range = FieldRange{0.0f, 90.0f}), SDENGINE_FIELD(shape_radius, .min = 0.0001f),
        SDENGINE_FIELD(shape_radius_thickness, .range = FieldRange{0.0f, 1.0f}),
        SDENGINE_FIELD(shape_arc, .range = FieldRange{0.0f, 360.0f}), SDENGINE_FIELD(shape_position),
        SDENGINE_FIELD(shape_rotation), SDENGINE_FIELD(shape_scale), SDENGINE_FIELD(color_over_lifetime_enabled),
        SDENGINE_FIELD(color_over_lifetime), SDENGINE_FIELD(size_over_lifetime_enabled),
        SDENGINE_FIELD(size_over_lifetime), SDENGINE_FIELD(rotation_over_lifetime_enabled),
        SDENGINE_FIELD(rotation_over_lifetime), SDENGINE_FIELD(texture_sheet_animation_enabled),
        SDENGINE_FIELD(texture_sheet_tiles_x, .range = FieldRange{1.0f, 511.0f}),
        SDENGINE_FIELD(texture_sheet_tiles_y, .range = FieldRange{1.0f, 511.0f}),
        SDENGINE_FIELD(texture_sheet_frame_over_time), SDENGINE_FIELD(texture_sheet_start_frame),
        SDENGINE_FIELD(texture_sheet_cycles, .min = 0.0f), SDENGINE_FIELD(velocity_over_lifetime_enabled),
        SDENGINE_FIELD(velocity_over_lifetime_x), SDENGINE_FIELD(velocity_over_lifetime_y),
        SDENGINE_FIELD(velocity_over_lifetime_z), SDENGINE_FIELD(velocity_over_lifetime_space),
        SDENGINE_FIELD(force_over_lifetime_enabled), SDENGINE_FIELD(force_over_lifetime_x),
        SDENGINE_FIELD(force_over_lifetime_y), SDENGINE_FIELD(force_over_lifetime_z),
        SDENGINE_FIELD(force_over_lifetime_space), SDENGINE_FIELD(force_over_lifetime_randomized),
        SDENGINE_FIELD(limit_velocity_over_lifetime_enabled), SDENGINE_FIELD(limit_velocity_speed),
        SDENGINE_FIELD(limit_velocity_dampen, .range = FieldRange{0.0f, 1.0f}), SDENGINE_FIELD(limit_velocity_drag),
        SDENGINE_FIELD(limit_velocity_multiply_drag_by_size), SDENGINE_FIELD(limit_velocity_multiply_drag_by_velocity),
        SDENGINE_FIELD(noise_enabled), SDENGINE_FIELD(noise_strength), SDENGINE_FIELD(noise_frequency, .min = 0.0001f),
        SDENGINE_FIELD(noise_octaves, .range = FieldRange{1.0f, 4.0f}), SDENGINE_FIELD(noise_damping),
        SDENGINE_FIELD(collision_enabled), SDENGINE_FIELD(collision_type),
        SDENGINE_FIELD(collision_planes, .visible_if = FieldCondition::Equals("collisionType", "Planes")),
        SDENGINE_FIELD(collision_dampen), SDENGINE_FIELD(collision_bounce), SDENGINE_FIELD(collision_lifetime_loss),
        SDENGINE_FIELD(collision_radius_scale, .min = 0.0001f),
        SDENGINE_FIELD(collision_collides_with, .visible_if = FieldCondition::Equals("collisionType", "World")),
        SDENGINE_FIELD(collision_send_messages), SDENGINE_FIELD(sub_emitters_enabled), SDENGINE_FIELD(sub_emitters))
}
