#include "pch.h"
#include "RenderPipeline/AtmosphereParameters.h"

namespace SDEngine::RenderPipeline
{
    AtmosphereParameters MakeAtmosphereParameters(const PhysicallyBasedSky& sky, Float3 sun_direction,
                                                  Float3 sun_color) noexcept
    {
        AtmosphereParameters p;
        p.bottom_radius = sky.planetary_radius.value;
        p.top_radius = sky.planetary_radius.value + sky.atmosphere_thickness.value;
        p.rayleigh_scale_height = sky.air_maximum_altitude.value;
        p.mie_scale_height = sky.aerosol_maximum_altitude.value;
        const Color air = sky.air_tint.value;
        p.rayleigh_scattering = {p.rayleigh_scattering.x * air.r, p.rayleigh_scattering.y * air.g,
                                 p.rayleigh_scattering.z * air.b};
        const Color aer = sky.aerosol_tint.value;
        const float d = sky.aerosol_density.value;
        p.mie_scattering = {p.mie_scattering.x * aer.r * d, p.mie_scattering.y * aer.g * d,
                            p.mie_scattering.z * aer.b * d};
        p.mie_absorption = {p.mie_absorption.x * d, p.mie_absorption.y * d, p.mie_absorption.z * d};
        p.mie_phase_g = sky.aerosol_anisotropy.value;
        const float oz = sky.ozone_density_dimmer.value;
        p.ozone_absorption = {p.ozone_absorption.x * oz, p.ozone_absorption.y * oz, p.ozone_absorption.z * oz};
        const Color g = sky.ground_tint.value;
        p.ground_albedo = {g.r, g.g, g.b};
        p.camera_height = sky.camera_height.value;
        p.sun_direction = sun_direction;
        p.sun_color = sun_color;
        return p;
    }

    std::array<float, 32> PackAtmosphereParameters(const AtmosphereParameters& p) noexcept
    {
        return {p.bottom_radius,         p.top_radius,
                p.rayleigh_scale_height, p.mie_scale_height,
                p.rayleigh_scattering.x, p.rayleigh_scattering.y,
                p.rayleigh_scattering.z, p.mie_phase_g,
                p.mie_scattering.x,      p.mie_scattering.y,
                p.mie_scattering.z,      p.ozone_center,
                p.mie_absorption.x,      p.mie_absorption.y,
                p.mie_absorption.z,      p.ozone_half_width,
                p.ozone_absorption.x,    p.ozone_absorption.y,
                p.ozone_absorption.z,    p.camera_height,
                p.ground_albedo.x,       p.ground_albedo.y,
                p.ground_albedo.z,       p.uniform_environment ? 1.0f : 0.0f,
                p.sun_direction.x,       p.sun_direction.y,
                p.sun_direction.z,       0.0f,
                p.sun_color.x,           p.sun_color.y,
                p.sun_color.z,           0.0f};
    }
}
