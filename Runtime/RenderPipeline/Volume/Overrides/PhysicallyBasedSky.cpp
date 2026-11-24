#include "pch.h"
#include "RenderPipeline/Volume/Overrides/PhysicallyBasedSky.h"

#include "RenderPipeline/Volume/VolumeComponentRegistration.h"

namespace SDEngine::RenderPipeline
{
    SDENGINE_VOLUME_COMPONENT(PhysicallyBasedSky, "Sky", SDENGINE_VOLUME_FIELD(planetary_radius),
                              SDENGINE_VOLUME_FIELD(atmosphere_thickness), SDENGINE_VOLUME_FIELD(air_maximum_altitude),
                              SDENGINE_VOLUME_FIELD(air_tint), SDENGINE_VOLUME_FIELD(aerosol_maximum_altitude),
                              SDENGINE_VOLUME_FIELD(aerosol_density), SDENGINE_VOLUME_FIELD(aerosol_tint),
                              SDENGINE_VOLUME_FIELD(aerosol_anisotropy), SDENGINE_VOLUME_FIELD(ozone_density_dimmer),
                              SDENGINE_VOLUME_FIELD(ground_tint), SDENGINE_VOLUME_FIELD(camera_height))
}
