#include <nlohmann/json.hpp>

#include "Scene/TestComponents.h"

#include "Core/Reflection/Reflect.h"
#include "Scene/ComponentRegistration.h"

SDENGINE_ENUM(TestMode, Off, On)

SDENGINE_COMPONENT(TestLamp, "Test", SDEngine::ClassId::Script, SDENGINE_FIELD(mode),
                   SDENGINE_FIELD(intensity, .min = 0.0f, .tooltip = "明るさ", .unit = "lux"),
                   SDENGINE_FIELD(count, .visible_if = SDEngine::FieldCondition::Equals("mode", "On")),
                   SDENGINE_FIELD(spot_angle))

SDENGINE_COMPONENT(TestPose, "Test", SDEngine::ClassId::Script, SDENGINE_FIELD(enabled), SDENGINE_FIELD(position),
                   SDENGINE_FIELD(rotation), SDENGINE_FIELD(tint), SDENGINE_FIELD(label), SDENGINE_FIELD(target),
                   SDENGINE_FIELD(texture, .asset_type = "Texture"), SDENGINE_FIELD(material, .asset_type = "Material"))

SDENGINE_COMPONENT(TestParticleValues, "Test", SDEngine::ClassId::Script, SDENGINE_FIELD(fade), SDENGINE_FIELD(ramp),
                   SDENGINE_FIELD(amount), SDENGINE_FIELD(tint), SDENGINE_FIELD(amounts))

SDENGINE_COMPONENT(TestFragile, "Test", SDEngine::ClassId::Script, SDENGINE_FIELD(value))
