#include "pch.h"
#include "Scene/Physics/Rigidbody.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_ENUM(RigidbodyInterpolation, None, Interpolate, Extrapolate)
    SDENGINE_ENUM(CollisionDetectionMode, Discrete, Continuous)

    SDENGINE_COMPONENT(Rigidbody, "Physics", ClassId::Rigidbody, SDENGINE_FIELD(mass, .min = 0.0001f),
                       SDENGINE_FIELD(linear_damping, .min = 0.0f), SDENGINE_FIELD(angular_damping, .min = 0.0f),
                       SDENGINE_FIELD(use_gravity), SDENGINE_FIELD(is_kinematic), SDENGINE_FIELD(interpolate),
                       SDENGINE_FIELD(collision_detection), SDENGINE_FIELD(freeze_position_x),
                       SDENGINE_FIELD(freeze_position_y), SDENGINE_FIELD(freeze_position_z),
                       SDENGINE_FIELD(freeze_rotation_x), SDENGINE_FIELD(freeze_rotation_y),
                       SDENGINE_FIELD(freeze_rotation_z))
}
