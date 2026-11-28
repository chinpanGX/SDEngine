#include "pch.h"
#include "RenderPipeline/PostProcess/Overrides/ChromaticAberration.h"

#include "Core/Reflection/Reflect.h"
#include "RenderPipeline/Volume/VolumeComponentRegistration.h"

namespace SDEngine::RenderPipeline
{
    SDENGINE_VOLUME_COMPONENT(ChromaticAberration, "Post-processing", SDENGINE_VOLUME_FIELD(intensity))
}
