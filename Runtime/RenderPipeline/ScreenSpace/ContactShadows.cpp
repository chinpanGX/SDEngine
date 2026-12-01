#include "pch.h"
#include "RenderPipeline/ScreenSpace/ContactShadows.h"

#include "RenderPipeline/Volume/VolumeComponentRegistration.h"

namespace SDEngine::RenderPipeline
{
    SDENGINE_VOLUME_COMPONENT(ContactShadows, "Lighting", SDENGINE_VOLUME_FIELD(enable), SDENGINE_VOLUME_FIELD(opacity),
                              SDENGINE_VOLUME_FIELD(length))
}
