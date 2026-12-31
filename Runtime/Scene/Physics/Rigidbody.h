#pragma once

#include <cstdint>

#include "Core/Reflection/TrackedBool.h"

namespace SDEngine::Scene
{
    // 値は Unity の RigidbodyInterpolation と同じ。
    enum class RigidbodyInterpolation : int32_t
    {
        None = 0,
        Interpolate = 1,
        Extrapolate = 2,
    };

    enum class CollisionDetectionMode : int32_t
    {
        Discrete = 0,
        Continuous = 1,
    };

    // 物理で動く体（データだけ）。単位はキログラム、メートル、秒。既定値は Unity と同じ。
    // mass が 0 以下か、値に数でないものがあるあいだは、体として使わない。負の減衰は 0 として使う。
    struct Rigidbody
    {
        // 変えると、物理の検索が世界と合わせ直す。
        static constexpr bool PHYSICS_TRACKED = true;

        float mass = 1.0f;
        float linear_damping = 0.0f;
        float angular_damping = 0.05f;
        bool use_gravity = true;
        TrackedBool is_kinematic = false;
        RigidbodyInterpolation interpolate = RigidbodyInterpolation::None;
        CollisionDetectionMode collision_detection = CollisionDetectionMode::Discrete;
        // ワールドの軸。
        bool freeze_position_x = false;
        bool freeze_position_y = false;
        bool freeze_position_z = false;
        // 体のローカルの軸。
        bool freeze_rotation_x = false;
        bool freeze_rotation_y = false;
        bool freeze_rotation_z = false;
    };
}
