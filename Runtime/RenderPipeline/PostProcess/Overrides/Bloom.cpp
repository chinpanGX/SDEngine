#include "pch.h"
#include "RenderPipeline/PostProcess/Overrides/Bloom.h"

#include "Core/Reflection/Reflect.h"
#include "RenderPipeline/Volume/VolumeComponentRegistration.h"

namespace SDEngine::RenderPipeline
{
    SDENGINE_ENUM(BloomDownscaleMode, Half, Quarter)
    SDENGINE_ENUM(BloomFilterMode, Gaussian, Dual, Kawase)

    SDENGINE_VOLUME_COMPONENT(Bloom, "Post-processing", SDENGINE_VOLUME_FIELD(threshold),
                              SDENGINE_VOLUME_FIELD(intensity), SDENGINE_VOLUME_FIELD(scatter),
                              SDENGINE_VOLUME_FIELD(tint), SDENGINE_VOLUME_FIELD(clamp),
                              SDENGINE_VOLUME_FIELD(high_quality_filtering), SDENGINE_VOLUME_FIELD(filter),
                              SDENGINE_VOLUME_FIELD(downscale), SDENGINE_VOLUME_FIELD(max_iterations),
                              SDENGINE_VOLUME_FIELD(dirt_texture), SDENGINE_VOLUME_FIELD(dirt_intensity))
}
