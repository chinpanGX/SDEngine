#include "pch.h"

#include "RenderPipeline/PostProcess/Overrides/DepthOfField.h"

#include "Core/Reflection/Reflect.h"
#include "RenderPipeline/Volume/VolumeComponentRegistration.h"

namespace SDEngine::RenderPipeline
{
    SDENGINE_ENUM(DepthOfFieldMode, Off, Gaussian, Bokeh)

    SDENGINE_VOLUME_COMPONENT(DepthOfField, "Post-processing", SDENGINE_VOLUME_FIELD(mode),
                              SDENGINE_VOLUME_FIELD(gaussian_start), SDENGINE_VOLUME_FIELD(gaussian_end),
                              SDENGINE_VOLUME_FIELD(gaussian_max_radius), SDENGINE_VOLUME_FIELD(high_quality_sampling),
                              SDENGINE_VOLUME_FIELD(focus_distance), SDENGINE_VOLUME_FIELD(aperture),
                              SDENGINE_VOLUME_FIELD(focal_length), SDENGINE_VOLUME_FIELD(blade_count),
                              SDENGINE_VOLUME_FIELD(blade_curvature), SDENGINE_VOLUME_FIELD(blade_rotation))
}
