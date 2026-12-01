#include "pch.h"

#include "RenderPipeline/PostProcess/Overrides/PaniniProjection.h"

#include "Core/Reflection/Reflect.h"
#include "RenderPipeline/Volume/VolumeComponentRegistration.h"

namespace SDEngine::RenderPipeline
{
    SDENGINE_VOLUME_COMPONENT(PaniniProjection, "Post-processing", SDENGINE_VOLUME_FIELD(distance),
                              SDENGINE_VOLUME_FIELD(crop_to_fit))
}
