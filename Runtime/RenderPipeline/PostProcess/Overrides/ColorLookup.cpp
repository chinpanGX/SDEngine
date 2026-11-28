#include "pch.h"
#include "RenderPipeline/PostProcess/Overrides/ColorLookup.h"

#include "Core/Reflection/Reflect.h"
#include "RenderPipeline/Volume/VolumeComponentRegistration.h"

namespace SDEngine::RenderPipeline
{
    SDENGINE_VOLUME_COMPONENT(ColorLookup, "Post-processing", SDENGINE_VOLUME_FIELD(texture),
                              SDENGINE_VOLUME_FIELD(contribution))
}
