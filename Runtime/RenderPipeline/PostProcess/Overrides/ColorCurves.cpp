#include "pch.h"
#include "RenderPipeline/PostProcess/Overrides/ColorCurves.h"

#include "Core/Reflection/Reflect.h"
#include "RenderPipeline/Volume/VolumeComponentRegistration.h"

namespace SDEngine::RenderPipeline
{
    SDENGINE_VOLUME_COMPONENT(ColorCurves, "Post-processing", SDENGINE_VOLUME_FIELD(master), SDENGINE_VOLUME_FIELD(red),
                              SDENGINE_VOLUME_FIELD(green), SDENGINE_VOLUME_FIELD(blue),
                              SDENGINE_VOLUME_FIELD(hue_vs_hue), SDENGINE_VOLUME_FIELD(hue_vs_sat),
                              SDENGINE_VOLUME_FIELD(sat_vs_sat), SDENGINE_VOLUME_FIELD(lum_vs_sat))
}
