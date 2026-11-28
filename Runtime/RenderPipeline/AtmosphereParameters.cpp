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

    Float3 ComputeSunTransmittance(const AtmosphereParameters& p) noexcept
    {
        const float r = p.bottom_radius + p.camera_height;
        const float mu = p.sun_direction.y;
        // 球との最初の正の交点（原点 (0, r, 0)、向き sun_direction）。
        const auto hit = [&](float radius) {
            const float b = r * mu;
            const float disc = b * b - (r * r - radius * radius);
            if (disc < 0.0f)
            {
                return -1.0f;
            }
            const float s = std::sqrt(disc);
            return -b - s > 0.0f ? -b - s : (-b + s > 0.0f ? -b + s : -1.0f);
        };
        if (hit(p.bottom_radius) > 0.0f)
        {
            return {0, 0, 0};
        }
        const float length = std::max(hit(p.top_radius), 0.0f);
        constexpr int STEP_COUNT = 64;
        const float dt = length / STEP_COUNT;
        Float3 depth{0, 0, 0};
        for (int i = 0; i < STEP_COUNT; ++i)
        {
            const float t = (static_cast<float>(i) + 0.5f) * dt;
            const float py = r + mu * t;
            const float px = std::sqrt(std::max(0.0f, 1.0f - mu * mu)) * t;
            const float h = std::max(std::sqrt(px * px + py * py) - p.bottom_radius, 0.0f);
            const float dr = std::exp(-h / p.rayleigh_scale_height);
            const float dm = std::exp(-h / p.mie_scale_height);
            const float doz = std::max(0.0f, 1.0f - std::abs(h - p.ozone_center) / p.ozone_half_width);
            depth.x += (p.rayleigh_scattering.x * dr + (p.mie_scattering.x + p.mie_absorption.x) * dm +
                        p.ozone_absorption.x * doz) *
                       dt;
            depth.y += (p.rayleigh_scattering.y * dr + (p.mie_scattering.y + p.mie_absorption.y) * dm +
                        p.ozone_absorption.y * doz) *
                       dt;
            depth.z += (p.rayleigh_scattering.z * dr + (p.mie_scattering.z + p.mie_absorption.z) * dm +
                        p.ozone_absorption.z * doz) *
                       dt;
        }
        return {std::exp(-depth.x), std::exp(-depth.y), std::exp(-depth.z)};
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
