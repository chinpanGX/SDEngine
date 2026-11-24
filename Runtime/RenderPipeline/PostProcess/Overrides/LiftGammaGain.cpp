#include "pch.h"
#include "RenderPipeline/PostProcess/Overrides/LiftGammaGain.h"

#include "Core/Reflection/Reflect.h"
#include "RenderPipeline/Volume/VolumeComponentRegistration.h"

namespace SDEngine::RenderPipeline
{
    SDENGINE_VOLUME_COMPONENT(LiftGammaGain, "Post-processing", SDENGINE_VOLUME_FIELD(lift),
                              SDENGINE_VOLUME_FIELD(gamma), SDENGINE_VOLUME_FIELD(gain))
}
