#include "pch.h"
#include "RenderPipeline/PostProcess/Overrides/WhiteBalance.h"

#include "Core/Reflection/Reflect.h"
#include "RenderPipeline/Volume/VolumeComponentRegistration.h"

namespace SDEngine::RenderPipeline
{
    SDENGINE_VOLUME_COMPONENT(WhiteBalance, "Post-processing", SDENGINE_VOLUME_FIELD(temperature),
                              SDENGINE_VOLUME_FIELD(tint))
}
