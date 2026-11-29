#include "pch.h"
#include "RenderPipeline/ScreenSpace/ScreenSpaceAmbientOcclusion.h"

#include "Core/Reflection/Reflect.h"
#include "RenderPipeline/Volume/VolumeComponentRegistration.h"

namespace SDEngine::RenderPipeline
{
    SDENGINE_ENUM(AmbientOcclusionMode, Ssao, Gtao)

    SDENGINE_VOLUME_COMPONENT(ScreenSpaceAmbientOcclusion, "Lighting", SDENGINE_VOLUME_FIELD(mode),
                              SDENGINE_VOLUME_FIELD(intensity), SDENGINE_VOLUME_FIELD(radius),
                              SDENGINE_VOLUME_FIELD(direct_lighting_strength), SDENGINE_VOLUME_FIELD(falloff_distance))
}
