#include "pch.h"
#include "RenderPipeline/PostProcess/Overrides/ShadowsMidtonesHighlights.h"

#include "Core/Reflection/Reflect.h"
#include "RenderPipeline/Volume/VolumeComponentRegistration.h"

namespace SDEngine::RenderPipeline
{
    SDENGINE_VOLUME_COMPONENT(ShadowsMidtonesHighlights, "Post-processing", SDENGINE_VOLUME_FIELD(shadows),
                              SDENGINE_VOLUME_FIELD(midtones), SDENGINE_VOLUME_FIELD(highlights),
                              SDENGINE_VOLUME_FIELD(shadows_start), SDENGINE_VOLUME_FIELD(shadows_end),
                              SDENGINE_VOLUME_FIELD(highlights_start), SDENGINE_VOLUME_FIELD(highlights_end))
}
