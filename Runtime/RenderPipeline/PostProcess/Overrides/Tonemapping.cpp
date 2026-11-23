#include "pch.h"
#include "RenderPipeline/PostProcess/Overrides/Tonemapping.h"

#include "Core/Reflection/Reflect.h"
#include "RenderPipeline/Volume/VolumeComponentRegistration.h"

namespace SDEngine::RenderPipeline
{
    SDENGINE_ENUM(TonemappingMode, None, Neutral, ACES, AgX, PbrNeutral)

    SDENGINE_VOLUME_COMPONENT(Tonemapping, "Post-processing", SDENGINE_VOLUME_FIELD(mode),
                              SDENGINE_VOLUME_FIELD(paper_white), SDENGINE_VOLUME_FIELD(min_nits),
                              SDENGINE_VOLUME_FIELD(max_nits))
}
