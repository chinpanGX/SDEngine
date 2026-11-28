#include "pch.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheGlobalIllumination.h"

#include "Core/Reflection/Reflect.h"
#include "RenderPipeline/Volume/VolumeComponentRegistration.h"

namespace SDEngine::RenderPipeline
{
    // Enum は、SDENGINE_VOLUME_COMPONENT より前に登録する（VolumeParameter.h）。
    SDENGINE_ENUM(SurfaceCacheState, Disabled, Enabled)

    SDENGINE_VOLUME_COMPONENT(SurfaceCacheGlobalIllumination, "Lighting", SDENGINE_VOLUME_FIELD(state),
                              SDENGINE_VOLUME_FIELD(size), SDENGINE_VOLUME_FIELD(sample_count),
                              SDENGINE_VOLUME_FIELD(temporal_smoothing), SDENGINE_VOLUME_FIELD(distance_fallback))
}
