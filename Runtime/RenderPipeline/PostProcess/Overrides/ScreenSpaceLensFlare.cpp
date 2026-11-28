#include "pch.h"
#include "RenderPipeline/PostProcess/Overrides/ScreenSpaceLensFlare.h"

#include "Core/Reflection/Reflect.h"
#include "RenderPipeline/Volume/VolumeComponentRegistration.h"

namespace SDEngine::RenderPipeline
{
    SDENGINE_ENUM(ScreenSpaceLensFlareResolution, Half, Quarter, Eighth)

    SDENGINE_VOLUME_COMPONENT(ScreenSpaceLensFlare, "Post-processing", SDENGINE_VOLUME_FIELD(intensity),
                              SDENGINE_VOLUME_FIELD(tint_color), SDENGINE_VOLUME_FIELD(bloom_mip),
                              SDENGINE_VOLUME_FIELD(first_flare_intensity),
                              SDENGINE_VOLUME_FIELD(secondary_flare_intensity),
                              SDENGINE_VOLUME_FIELD(warped_flare_intensity), SDENGINE_VOLUME_FIELD(warped_flare_scale),
                              SDENGINE_VOLUME_FIELD(samples), SDENGINE_VOLUME_FIELD(sample_dimmer),
                              SDENGINE_VOLUME_FIELD(vignette_effect), SDENGINE_VOLUME_FIELD(starting_position),
                              SDENGINE_VOLUME_FIELD(scale), SDENGINE_VOLUME_FIELD(streaks_intensity),
                              SDENGINE_VOLUME_FIELD(streaks_length), SDENGINE_VOLUME_FIELD(streaks_orientation),
                              SDENGINE_VOLUME_FIELD(streaks_threshold), SDENGINE_VOLUME_FIELD(resolution),
                              SDENGINE_VOLUME_FIELD(chromatic_aberration_intensity))
}
