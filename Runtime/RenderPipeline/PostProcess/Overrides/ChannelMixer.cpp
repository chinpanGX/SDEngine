#include "pch.h"
#include "RenderPipeline/PostProcess/Overrides/ChannelMixer.h"

#include "Core/Reflection/Reflect.h"
#include "RenderPipeline/Volume/VolumeComponentRegistration.h"

namespace SDEngine::RenderPipeline
{
    SDENGINE_VOLUME_COMPONENT(ChannelMixer, "Post-processing", SDENGINE_VOLUME_FIELD(red_out_red_in),
                              SDENGINE_VOLUME_FIELD(red_out_green_in), SDENGINE_VOLUME_FIELD(red_out_blue_in),
                              SDENGINE_VOLUME_FIELD(green_out_red_in), SDENGINE_VOLUME_FIELD(green_out_green_in),
                              SDENGINE_VOLUME_FIELD(green_out_blue_in), SDENGINE_VOLUME_FIELD(blue_out_red_in),
                              SDENGINE_VOLUME_FIELD(blue_out_green_in), SDENGINE_VOLUME_FIELD(blue_out_blue_in))
}
