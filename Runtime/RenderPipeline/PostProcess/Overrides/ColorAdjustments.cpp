#include "pch.h"
#include "RenderPipeline/PostProcess/Overrides/ColorAdjustments.h"

#include "Core/Reflection/Reflect.h"
#include "RenderPipeline/Volume/VolumeComponentRegistration.h"

namespace SDEngine::RenderPipeline
{
    SDENGINE_VOLUME_COMPONENT(ColorAdjustments, "Post-processing", SDENGINE_VOLUME_FIELD(post_exposure),
                              SDENGINE_VOLUME_FIELD(contrast), SDENGINE_VOLUME_FIELD(color_filter),
                              SDENGINE_VOLUME_FIELD(hue_shift), SDENGINE_VOLUME_FIELD(saturation))
}
