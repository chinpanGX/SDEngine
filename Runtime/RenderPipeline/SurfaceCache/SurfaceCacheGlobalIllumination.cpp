#include "pch.h"
#include "RenderPipeline/SurfaceCache/SurfaceCacheGlobalIllumination.h"

#include "Core/Reflection/Reflect.h"
#include "RenderPipeline/Volume/VolumeComponentRegistration.h"

namespace SDEngine::RenderPipeline
{
    // Enum は、SDENGINE_VOLUME_COMPONENT より前に登録する（VolumeParameter.h）。
    SDENGINE_ENUM(SurfaceCacheState, Disabled, Enabled)
    SDENGINE_ENUM(SurfaceCacheQuality, Low, Medium, High, Custom)

    // 並びは仕様書（FR-GI-05）の順。Size、Distance Fallback、Sample Count は Quality が Custom のときだけ編集できる。
    SDENGINE_VOLUME_COMPONENT(SurfaceCacheGlobalIllumination, "Lighting", SDENGINE_VOLUME_FIELD(state),
                              SDENGINE_VOLUME_FIELD(intensity), SDENGINE_VOLUME_FIELD(quality),
                              SDENGINE_VOLUME_FIELD(size, .enabled_if = FieldCondition::Equals("quality", "Custom")),
                              SDENGINE_VOLUME_FIELD(distance_fallback,
                                                    .enabled_if = FieldCondition::Equals("quality", "Custom")),
                              SDENGINE_VOLUME_FIELD(sample_count,
                                                    .enabled_if = FieldCondition::Equals("quality", "Custom")),
                              SDENGINE_VOLUME_FIELD(warm_up_sample_multiplier),
                              SDENGINE_VOLUME_FIELD(temporal_smoothing), SDENGINE_VOLUME_FIELD(patch_budget))
}
