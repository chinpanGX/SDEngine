#include <nlohmann/json.hpp>

#include "RenderPipeline/VolumeTestComponents.h"

#include "Core/Reflection/Reflect.h"
#include "RenderPipeline/Volume/VolumeComponentRegistration.h"

SDENGINE_ENUM(TestVolumeQuality, Low, High, Ultra)

SDENGINE_VOLUME_COMPONENT(TestVolumeAll, "Post-processing",
                          SDENGINE_VOLUME_FIELD(float_value, .tooltip = "ふつうの float"),
                          SDENGINE_VOLUME_FIELD(clamped_value), SDENGINE_VOLUME_FIELD(floor_value),
                          SDENGINE_VOLUME_FIELD(tint), SDENGINE_VOLUME_FIELD(flag), SDENGINE_VOLUME_FIELD(quality),
                          SDENGINE_VOLUME_FIELD(mask), SDENGINE_VOLUME_FIELD(response), SDENGINE_VOLUME_FIELD(center))

SDENGINE_VOLUME_COMPONENT(TestVolumeSecond, "Lighting", SDENGINE_VOLUME_FIELD(strength))
