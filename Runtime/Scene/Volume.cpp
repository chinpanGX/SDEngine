#include "pch.h"
#include "Scene/Volume.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_ENUM(VolumeMode, Global, Local)
    SDENGINE_ENUM(VolumeShape, Box, Sphere)

    SDENGINE_COMPONENT(
        Volume, "Rendering", ClassId::Script, SDENGINE_FIELD(enabled), SDENGINE_FIELD(mode),
        SDENGINE_FIELD(shape, .visible_if = FieldCondition::Equals("mode", "Local")),
        SDENGINE_FIELD(blend_distance, .min = 0.0f, .visible_if = FieldCondition::Equals("mode", "Local")),
        SDENGINE_FIELD(weight, .range = FieldRange{0.0f, 1.0f}), SDENGINE_FIELD(priority), SDENGINE_FIELD(profile),
        SDENGINE_FIELD(center, .visible_if = FieldCondition::Equals("mode", "Local")),
        SDENGINE_FIELD(size, .visible_if = FieldCondition::And({FieldCondition::Equals("mode", "Local"),
                                                                FieldCondition::Equals("shape", "Box")})),
        SDENGINE_FIELD(radius, .min = 0.0f,
                       .visible_if = FieldCondition::And({FieldCondition::Equals("mode", "Local"),
                                                          FieldCondition::Equals("shape", "Sphere")})))
}
