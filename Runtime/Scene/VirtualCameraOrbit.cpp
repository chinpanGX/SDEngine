#include "pch.h"
#include "Scene/VirtualCameraOrbit.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/CameraMotionMath.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_COMPONENT(
        VirtualCameraOrbit, "Camera", ClassId::Script, SDENGINE_FIELD(target_offset),
        SDENGINE_FIELD(radius, .min = 0.0f),
        SDENGINE_FIELD(horizontal_axis, .range = FieldRange{ORBIT_HORIZONTAL_MIN, ORBIT_HORIZONTAL_MAX}),
        SDENGINE_FIELD(vertical_axis, .range = FieldRange{ORBIT_VERTICAL_LIMIT_MIN, ORBIT_VERTICAL_LIMIT_MAX}),
        SDENGINE_FIELD(vertical_axis_min, .range = FieldRange{ORBIT_VERTICAL_LIMIT_MIN, ORBIT_VERTICAL_LIMIT_MAX}),
        SDENGINE_FIELD(vertical_axis_max, .range = FieldRange{ORBIT_VERTICAL_LIMIT_MIN, ORBIT_VERTICAL_LIMIT_MAX}),
        SDENGINE_FIELD(radial_axis, .min = ORBIT_RADIAL_MIN, .max = ORBIT_RADIAL_MAX), SDENGINE_FIELD(position_damping))
}
