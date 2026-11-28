#include "pch.h"
#include "RenderPipeline/PostProcess/Overrides/ExposureOverride.h"

#include "Core/Reflection/Reflect.h"
#include "RenderPipeline/Volume/VolumeComponentRegistration.h"

namespace SDEngine::RenderPipeline
{
    SDENGINE_ENUM(ExposureMode, Fixed, Automatic, PhysicalCamera)
    SDENGINE_ENUM(ExposureMeteringMode, Average, Spot, CenterWeighted)
    SDENGINE_ENUM(ExposureLuminanceSource, LightingBuffer, ColorBuffer)
    SDENGINE_ENUM(ExposureAdaptationMode, Fixed, Progressive)

    SDENGINE_VOLUME_COMPONENT(Exposure, "Exposure", SDENGINE_VOLUME_FIELD(mode), SDENGINE_VOLUME_FIELD(metering_mode),
                              SDENGINE_VOLUME_FIELD(luminance_source), SDENGINE_VOLUME_FIELD(fixed_exposure),
                              SDENGINE_VOLUME_FIELD(compensation), SDENGINE_VOLUME_FIELD(limit_min),
                              SDENGINE_VOLUME_FIELD(limit_max), SDENGINE_VOLUME_FIELD(adaptation_mode),
                              SDENGINE_VOLUME_FIELD(adaptation_speed_dark_to_light),
                              SDENGINE_VOLUME_FIELD(adaptation_speed_light_to_dark),
                              SDENGINE_VOLUME_FIELD(histogram_percentage_low),
                              SDENGINE_VOLUME_FIELD(histogram_percentage_high),
                              SDENGINE_VOLUME_FIELD(use_curve_remapping), SDENGINE_VOLUME_FIELD(use_mask),
                              SDENGINE_VOLUME_FIELD(use_procedural_mask))
}
