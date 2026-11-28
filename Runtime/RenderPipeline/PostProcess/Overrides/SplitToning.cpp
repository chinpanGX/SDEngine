#include "pch.h"
#include "RenderPipeline/PostProcess/Overrides/SplitToning.h"

#include "Core/Reflection/Reflect.h"
#include "RenderPipeline/Volume/VolumeComponentRegistration.h"

namespace SDEngine::RenderPipeline
{
    SDENGINE_VOLUME_COMPONENT(SplitToning, "Post-processing", SDENGINE_VOLUME_FIELD(shadows),
                              SDENGINE_VOLUME_FIELD(highlights), SDENGINE_VOLUME_FIELD(balance))
}
