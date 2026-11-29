#include "pch.h"
#include "RenderPipeline/PostProcess/Overrides/Tonemapping.h"

#include "Core/Reflection/Reflect.h"
#include "RenderPipeline/Volume/VolumeComponentRegistration.h"

namespace SDEngine::RenderPipeline
{
    SDENGINE_ENUM(TonemappingMode, None, Neutral, ACES, AgX, PbrNeutral)
    SDENGINE_ENUM(NeutralRangeReductionMode, Reinhard, BT2390)
    SDENGINE_ENUM(HDRACESPreset, ACES1000Nits, ACES2000Nits, ACES4000Nits)

    SDENGINE_VOLUME_COMPONENT(Tonemapping, "Post-processing", SDENGINE_VOLUME_FIELD(mode),
                              SDENGINE_VOLUME_FIELD(neutral_HDR_range_reduction_mode),
                              SDENGINE_VOLUME_FIELD(aces_preset), SDENGINE_VOLUME_FIELD(agx_contrast),
                              SDENGINE_VOLUME_FIELD(agx_mid_grey), SDENGINE_VOLUME_FIELD(hue_shift_amount),
                              SDENGINE_VOLUME_FIELD(detect_paper_white), SDENGINE_VOLUME_FIELD(paper_white),
                              SDENGINE_VOLUME_FIELD(detect_brightness_limits), SDENGINE_VOLUME_FIELD(min_nits),
                              SDENGINE_VOLUME_FIELD(max_nits))
}
