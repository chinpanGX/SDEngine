#include "pch.h"
#include "RenderPipeline/ScreenSpace/ScreenSpaceReflection.h"

#include "Core/Reflection/Reflect.h"
#include "RenderPipeline/Volume/VolumeComponentRegistration.h"

namespace SDEngine::RenderPipeline
{
    SDENGINE_ENUM(ScreenSpaceReflectionMode, Disabled, OpaquesOnly, OpaquesAndTransparents)

    SDENGINE_VOLUME_COMPONENT(ScreenSpaceReflection, "Lighting", SDENGINE_VOLUME_FIELD(mode),
                              SDENGINE_VOLUME_FIELD(reflection_strength), SDENGINE_VOLUME_FIELD(max_ray_steps),
                              SDENGINE_VOLUME_FIELD(object_thickness), SDENGINE_VOLUME_FIELD(minimum_smoothness),
                              SDENGINE_VOLUME_FIELD(smoothness_fade_start),
                              SDENGINE_VOLUME_FIELD(screen_edge_fade_distance), SDENGINE_VOLUME_FIELD(normal_fade))
}
