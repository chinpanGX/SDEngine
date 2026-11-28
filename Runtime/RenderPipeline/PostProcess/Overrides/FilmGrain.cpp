#include "pch.h"
#include "RenderPipeline/PostProcess/Overrides/FilmGrain.h"

#include "Core/Reflection/Reflect.h"
#include "RenderPipeline/Volume/VolumeComponentRegistration.h"

namespace SDEngine::RenderPipeline
{
    SDENGINE_ENUM(FilmGrainLookup, Thin1, Thin2, Medium1, Medium2, Medium3, Medium4, Medium5, Medium6, Large01, Large02,
                  Custom)

    SDENGINE_VOLUME_COMPONENT(FilmGrain, "Post-processing", SDENGINE_VOLUME_FIELD(type),
                              SDENGINE_VOLUME_FIELD(intensity), SDENGINE_VOLUME_FIELD(response),
                              SDENGINE_VOLUME_FIELD(texture))
}
