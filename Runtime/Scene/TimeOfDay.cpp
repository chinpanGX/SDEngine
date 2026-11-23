#include "pch.h"
#include "Scene/TimeOfDay.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

namespace SDEngine::Scene
{
    SDENGINE_COMPONENT(TimeOfDay, "Rendering", ClassId::Script, SDENGINE_FIELD(time, .range = FieldRange{0.0f, 1.0f}),
                       SDENGINE_FIELD(day_length, .min = TimeOfDay::MIN_DAY_LENGTH, .unit = "sec"),
                       SDENGINE_FIELD(sun_source, .required_components = {"Light"}),
                       SDENGINE_FIELD(orbit_tilt, .range = FieldRange{0.0f, 89.0f}, .unit = "deg"))
}
