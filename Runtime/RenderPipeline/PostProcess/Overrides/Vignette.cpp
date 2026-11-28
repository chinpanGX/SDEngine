#include "pch.h"
#include "RenderPipeline/PostProcess/Overrides/Vignette.h"

#include "Core/Reflection/Reflect.h"
#include "RenderPipeline/Volume/VolumeComponentRegistration.h"

namespace SDEngine::RenderPipeline
{
    SDENGINE_VOLUME_COMPONENT(Vignette, "Post-processing", SDENGINE_VOLUME_FIELD(color), SDENGINE_VOLUME_FIELD(center),
                              SDENGINE_VOLUME_FIELD(intensity), SDENGINE_VOLUME_FIELD(smoothness),
                              SDENGINE_VOLUME_FIELD(rounded))
}
