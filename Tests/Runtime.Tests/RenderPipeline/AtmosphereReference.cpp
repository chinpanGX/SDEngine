#include "RenderPipeline/AtmosphereReference.h"

#include <algorithm>
#include <cmath>

namespace SDEngine::Tests
{
    namespace
    {
        constexpr double PI = 3.14159265358979323846;
        constexpr int TABLE_DIRECTION_SIDE = 8; // シェーダの MS_DIRECTION_SIDE と同じ（8 x 8 = 64 方向）
        constexpr int TABLE_VIEW_STEPS = 48;
        constexpr int TABLE_SUN_STEPS = 24;

        using V3 = std::array<double, 3>;

        V3 operator+(const V3& a, const V3& b)
        {
            return {a[0] + b[0], a[1] + b[1], a[2] + b[2]};
        }
        V3 operator*(const V3& a, double s)
        {
            return {a[0] * s, a[1] * s, a[2] * s};
        }
        V3 operator*(const V3& a, const V3& b)
        {
            return {a[0] * b[0], a[1] * b[1], a[2] * b[2]};
        }
        double Dot(const V3& a, const V3& b)
        {
            return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
        }
        double Length(const V3& a)
        {
            return std::sqrt(Dot(a, a));
        }

        V3 ToV3(const Float3& v)
        {
            return {v.x, v.y, v.z};
        }

        struct Atm
        {
            double bottom, top, rayleigh_height, mie_height, mie_g, ozone_center, ozone_half_width, camera_height;
            V3 rayleigh_scattering, mie_scattering, mie_absorption, ozone_absorption, ground_albedo, sun_color;
        };

        Atm MakeAtm(const RenderPipeline::AtmosphereParameters& p)
        {
            return {p.bottom_radius,        p.top_radius,           p.rayleigh_scale_height,
                    p.mie_scale_height,     p.mie_phase_g,          p.ozone_center,
                    p.ozone_half_width,     p.camera_height,        ToV3(p.rayleigh_scattering),
                    ToV3(p.mie_scattering), ToV3(p.mie_absorption), ToV3(p.ozone_absorption),
                    ToV3(p.ground_albedo),  ToV3(p.sun_color)};
        }

        struct Medium
        {
            V3 rayleigh, mie, extinction;
        };

        Medium SampleMedium(const Atm& a, double h)
        {
            h = std::max(h, 0.0); // シェーダと同じく、地面の下は地面の密度で打ち切る
            const double dr = std::exp(-h / a.rayleigh_height);
            const double dm = std::exp(-h / a.mie_height);
            const double doz = std::max(0.0, 1.0 - std::abs(h - a.ozone_center) / a.ozone_half_width);
            Medium m;
            m.rayleigh = a.rayleigh_scattering * dr;
            m.mie = a.mie_scattering * dm;
            m.extinction = m.rayleigh + m.mie + a.mie_absorption * dm + a.ozone_absorption * doz;
            return m;
        }

        double RaySphere(const V3& origin, const V3& dir, double radius)
        {
            const double b = Dot(origin, dir);
            const double c = Dot(origin, origin) - radius * radius;
            const double disc = b * b - c;
            if (disc < 0.0)
            {
                return -1.0;
            }
            const double s = std::sqrt(disc);
            const double t0 = -b - s;
            const double t1 = -b + s;
            return t0 > 0.0 ? t0 : (t1 > 0.0 ? t1 : -1.0);
        }

        double RayleighPhase(double c)
        {
            return 3.0 / (16.0 * PI) * (1.0 + c * c);
        }

        double MiePhase(double g, double c)
        {
            const double k = 3.0 / (8.0 * PI) * (1.0 - g * g) / (2.0 + g * g);
            return k * (1.0 + c * c) / std::pow(std::max(1.0 + g * g - 2.0 * g * c, 1e-6), 1.5);
        }

        // 点 p から太陽までの透過率を、LUT を使わず直接積分する。惑星に隠れていれば 0。
        V3 SunTransmittance(const Atm& a, const V3& sun, const V3& p, int steps)
        {
            if (RaySphere(p, sun, a.bottom) > 0.0)
            {
                return {0, 0, 0};
            }
            const double len = std::max(RaySphere(p, sun, a.top), 0.0);
            const double dt = len / steps;
            V3 depth{0, 0, 0};
            for (int i = 0; i < steps; ++i)
            {
                const V3 q = p + sun * ((i + 0.5) * dt);
                depth = depth + SampleMedium(a, Length(q) - a.bottom).extinction * dt;
            }
            return {std::exp(-depth[0]), std::exp(-depth[1]), std::exp(-depth[2])};
        }

        // 高さ r（惑星の中心から）、太陽の天頂角の cos が mu_s の Ψms（Hillaire 2020 式 9）。シェーダの
        // MultiScatteringMain と同じ式。
        V3 ComputePsi(const Atm& a, double r, double mu_s)
        {
            const V3 sun{std::sqrt(std::max(0.0, 1.0 - mu_s * mu_s)), mu_s, 0.0};
            const V3 origin{0, r, 0};
            V3 l1{0, 0, 0};
            V3 fms{0, 0, 0};
            for (int dy = 0; dy < TABLE_DIRECTION_SIDE; ++dy)
            {
                for (int dx = 0; dx < TABLE_DIRECTION_SIDE; ++dx)
                {
                    const double cos_t = 1.0 - 2.0 * (dy + 0.5) / TABLE_DIRECTION_SIDE;
                    const double phi = 2.0 * PI * (dx + 0.5) / TABLE_DIRECTION_SIDE;
                    const double sin_t = std::sqrt(std::max(0.0, 1.0 - cos_t * cos_t));
                    const V3 dir{sin_t * std::cos(phi), cos_t, sin_t * std::sin(phi)};

                    const double tg = RaySphere(origin, dir, a.bottom);
                    const bool hit_ground = tg > 0.0;
                    const double len = hit_ground ? tg : RaySphere(origin, dir, a.top);
                    const double dt = std::max(len, 0.0) / TABLE_VIEW_STEPS;
                    V3 throughput{1, 1, 1};
                    for (int i = 0; i < TABLE_VIEW_STEPS; ++i)
                    {
                        const V3 p = origin + dir * ((i + 0.5) * dt);
                        const Medium m = SampleMedium(a, Length(p) - a.bottom);
                        const V3 scattering = m.rayleigh + m.mie;
                        const V3 sun_t = SunTransmittance(a, sun, p, TABLE_SUN_STEPS);
                        for (int c = 0; c < 3; ++c)
                        {
                            const double step_t = std::exp(-m.extinction[c] * dt);
                            const double inv_ext = 1.0 / std::max(m.extinction[c], 1e-12);
                            const double source = sun_t[c] * scattering[c] / (4.0 * PI);
                            l1[c] += throughput[c] * (source - source * step_t) * inv_ext;
                            fms[c] += throughput[c] * (scattering[c] - scattering[c] * step_t) * inv_ext;
                            throughput[c] *= step_t;
                        }
                    }
                    if (hit_ground)
                    {
                        const V3 pg = origin + dir * len;
                        const V3 n = pg * (1.0 / Length(pg));
                        const double cos_n = std::max(0.0, Dot(n, sun));
                        const V3 sun_t = SunTransmittance(a, sun, pg, TABLE_SUN_STEPS);
                        l1 = l1 + throughput * a.ground_albedo * sun_t * (cos_n / PI);
                    }
                }
            }
            const double inv_n = 1.0 / (TABLE_DIRECTION_SIDE * TABLE_DIRECTION_SIDE);
            V3 psi{};
            for (int c = 0; c < 3; ++c)
            {
                psi[c] = l1[c] * inv_n / (1.0 - fms[c] * inv_n);
            }
            return psi;
        }
    }

    AtmosphereReference::AtmosphereReference(const RenderPipeline::AtmosphereParameters& p,
                                             const AtmosphereReferenceSteps& s)
        : parameters(p), steps(s)
    {
        const Atm a = MakeAtm(p);
        for (int i = 0; i < PSI_HEIGHTS; ++i)
        {
            const double t = static_cast<double>(i) / (PSI_HEIGHTS - 1);
            const double r = a.bottom + 1e-3 +
                             (a.top - a.bottom - 1e-3) * t * t; // 地面の真上は、球との交点が決まらないので 1 m 浮かす
            for (int j = 0; j < PSI_ANGLES; ++j)
            {
                const double mu_s = -1.0 + 2.0 * j / (PSI_ANGLES - 1);
                this->psi_table[i][j] = ComputePsi(a, r, mu_s);
            }
        }
    }

    std::array<double, 3> AtmosphereReference::Radiance(const ReferenceVec3& d) const
    {
        const Atm a = MakeAtm(this->parameters);
        const V3 dir{d.x, d.y, d.z};
        const double sun_y = this->parameters.sun_direction.y;
        const V3 sun{std::sqrt(std::max(0.0, 1.0 - sun_y * sun_y)), sun_y, 0.0};
        const V3 origin{0, a.bottom + a.camera_height, 0};

        const double tg = RaySphere(origin, dir, a.bottom);
        const bool hit_ground = tg > 0.0;
        const double len = hit_ground ? tg : RaySphere(origin, dir, a.top);
        const double cos_sun = Dot(dir, sun);
        const double phase_r = RayleighPhase(cos_sun);
        const double phase_m = MiePhase(a.mie_g, cos_sun);

        V3 radiance{0, 0, 0};
        V3 throughput{1, 1, 1};
        for (int i = 0; i < this->steps.view; ++i)
        {
            // シェーダと同じく視点の近くを細かく刻む（t = len * u^2）。
            const double u0 = static_cast<double>(i) / this->steps.view;
            const double u1 = static_cast<double>(i + 1) / this->steps.view;
            const double t0 = std::max(len, 0.0) * u0 * u0;
            const double t1 = std::max(len, 0.0) * u1 * u1;
            const double dt = t1 - t0;
            const V3 p = origin + dir * (0.5 * (t0 + t1));
            const double pr = Length(p);
            const Medium m = SampleMedium(a, pr - a.bottom);
            const double mu_s = Dot(p, sun) / pr;

            const V3 psi = this->LookupPsi((pr - a.bottom) / (a.top - a.bottom), mu_s);
            const V3 sun_t = SunTransmittance(a, sun, p, this->steps.transmittance);
            for (int c = 0; c < 3; ++c)
            {
                const double source = a.sun_color[c] * (sun_t[c] * (m.rayleigh[c] * phase_r + m.mie[c] * phase_m) +
                                                        psi[c] * (m.rayleigh[c] + m.mie[c]));
                const double step_t = std::exp(-m.extinction[c] * dt);
                radiance[c] += throughput[c] * (source - source * step_t) / std::max(m.extinction[c], 1e-12);
                throughput[c] *= step_t;
            }
        }
        if (hit_ground)
        {
            const V3 pg = origin + dir * len;
            const V3 n = pg * (1.0 / Length(pg));
            const V3 sun_t = SunTransmittance(a, sun, pg, this->steps.transmittance);
            radiance =
                radiance + throughput * a.sun_color * a.ground_albedo * sun_t * (std::max(0.0, Dot(n, sun)) / PI);
        }
        return radiance;
    }

    std::array<double, 3> AtmosphereReference::LookupPsi(double altitude_ratio, double mu_s) const
    {
        const double ft = std::sqrt(std::clamp(altitude_ratio, 0.0, 1.0)) * (PSI_HEIGHTS - 1);
        const double fa = (std::clamp(mu_s, -1.0, 1.0) * 0.5 + 0.5) * (PSI_ANGLES - 1);
        const int i0 = std::min(static_cast<int>(ft), PSI_HEIGHTS - 2);
        const int j0 = std::min(static_cast<int>(fa), PSI_ANGLES - 2);
        const double fi = ft - i0;
        const double fj = fa - j0;
        V3 psi{};
        for (int c = 0; c < 3; ++c)
        {
            const double lo = this->psi_table[i0][j0][c] * (1 - fj) + this->psi_table[i0][j0 + 1][c] * fj;
            const double hi = this->psi_table[i0 + 1][j0][c] * (1 - fj) + this->psi_table[i0 + 1][j0 + 1][c] * fj;
            psi[c] = lo * (1 - fi) + hi * fi;
        }
        return psi;
    }

    std::array<double, 4> AtmosphereReference::IntegrateAerialPerspective(const ReferenceVec3& d,
                                                                          double distance_km) const
    {
        constexpr double MIN_ALTITUDE_KM = 0.01; // AerialPerspectiveLut.hlsl と同じ
        const Atm a = MakeAtm(this->parameters);
        const V3 dir{d.x, d.y, d.z};
        const double sun_y = this->parameters.sun_direction.y;
        const V3 sun{std::sqrt(std::max(0.0, 1.0 - sun_y * sun_y)), sun_y, 0.0};
        const V3 origin{0, a.bottom + a.camera_height, 0};
        const double cos_sun = Dot(dir, sun);
        const double phase_r = RayleighPhase(cos_sun);
        const double phase_m = MiePhase(a.mie_g, cos_sun);

        V3 scattering{0, 0, 0};
        V3 throughput{1, 1, 1};
        const double dt = std::max(distance_km, 0.0) / this->steps.view;
        for (int i = 0; i < this->steps.view; ++i)
        {
            const V3 raw = origin + dir * ((i + 0.5) * dt);
            const double raw_r = Length(raw);
            const double r = std::max(raw_r, a.bottom + MIN_ALTITUDE_KM);
            const V3 p = raw * (r / raw_r);
            const Medium m = SampleMedium(a, r - a.bottom);
            const V3 psi = this->LookupPsi((r - a.bottom) / (a.top - a.bottom), Dot(p, sun) / r);
            const V3 sun_t = SunTransmittance(a, sun, p, this->steps.transmittance);
            for (int c = 0; c < 3; ++c)
            {
                const double source = a.sun_color[c] * (sun_t[c] * (m.rayleigh[c] * phase_r + m.mie[c] * phase_m) +
                                                        psi[c] * (m.rayleigh[c] + m.mie[c]));
                const double step_t = std::exp(-m.extinction[c] * dt);
                scattering[c] += throughput[c] * (source - source * step_t) / std::max(m.extinction[c], 1e-12);
                throughput[c] *= step_t;
            }
        }
        return {scattering[0], scattering[1], scattering[2], (throughput[0] + throughput[1] + throughput[2]) / 3.0};
    }
}
