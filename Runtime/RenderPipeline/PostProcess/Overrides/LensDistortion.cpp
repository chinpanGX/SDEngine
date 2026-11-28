#include "pch.h"
#include "RenderPipeline/PostProcess/Overrides/LensDistortion.h"

#include "Core/Reflection/Reflect.h"
#include "RenderPipeline/Volume/VolumeComponentRegistration.h"

namespace SDEngine::RenderPipeline
{
    SDENGINE_VOLUME_COMPONENT(LensDistortion, "Post-processing", SDENGINE_VOLUME_FIELD(intensity),
                              SDENGINE_VOLUME_FIELD(x_multiplier), SDENGINE_VOLUME_FIELD(y_multiplier),
                              SDENGINE_VOLUME_FIELD(center), SDENGINE_VOLUME_FIELD(scale))
}
