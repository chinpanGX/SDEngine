#include "pch.h"
#include "RenderPipeline/Toon/MToonReference.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace SDEngine::RenderPipeline::MToonReference
{
    namespace
    {
        struct V3
        {
            double x, y, z;
        };

        V3 Widen(const float3& v)
        {
            return {v.x, v.y, v.z};
        }
        double Dot(const V3& a, const V3& b)
        {
            return a.x * b.x + a.y * b.y + a.z * b.z;
        }
        double Saturate(double v)
        {
            return std::clamp(v, 0.0, 1.0);
        }
        double Mix(double a, double b, double t)
        {
            return a * (1.0 - t) + b * t;
        }
        Double3 Mix(const V3& a, const V3& b, double t)
        {
            return {Mix(a.x, b.x, t), Mix(a.y, b.y, t), Mix(a.z, b.z, t)};
        }

        // 球面調和関数の基底（実数の SH、L = 0 から 2）。
        std::array<double, 9> ShBasis(const V3& n)
        {
            return {0.5 * std::sqrt(1.0 / std::numbers::pi),
                    std::sqrt(3.0 / (4.0 * std::numbers::pi)) * n.y,
                    std::sqrt(3.0 / (4.0 * std::numbers::pi)) * n.z,
                    std::sqrt(3.0 / (4.0 * std::numbers::pi)) * n.x,
                    0.5 * std::sqrt(15.0 / std::numbers::pi) * n.x * n.y,
                    0.5 * std::sqrt(15.0 / std::numbers::pi) * n.y * n.z,
                    0.25 * std::sqrt(5.0 / std::numbers::pi) * (3.0 * n.z * n.z - 1.0),
                    0.5 * std::sqrt(15.0 / std::numbers::pi) * n.x * n.z,
                    0.25 * std::sqrt(15.0 / std::numbers::pi) * (n.x * n.x - n.y * n.y)};
        }

        // 放射輝度の SH9 から、放射照度を pi で割った値（Lambert の畳み込み: L0 は pi、L1 は 2pi/3、L2 は pi/4）。
        V3 Irradiance(const MToonSh9& sh, const V3& n)
        {
            constexpr std::array<double, 9> band = {1.0, 2.0 / 3.0, 2.0 / 3.0, 2.0 / 3.0, 0.25, 0.25, 0.25, 0.25, 0.25};
            const std::array<double, 9> basis = ShBasis(n);
            V3 sum{0, 0, 0};
            for (size_t i = 0; i < 9; ++i)
            {
                const double w = band[i] * basis[i];
                sum.x += sh.c[i].x * w;
                sum.y += sh.c[i].y * w;
                sum.z += sh.c[i].z * w;
            }
            return sum;
        }
    }

    // 仕様 shadingShift、shadingToony: shading = linearstep(-1 + toony, 1 - toony, dot(N, L) +
    // shift)。影の減衰を掛ける。
    double ShadingFactor(const MToonSurface& surface, const MToonLight& light)
    {
        const double shading = Dot(Widen(surface.normal), Widen(light.direction)) + surface.shading_shift;
        const double lo = -1.0 + surface.shading_toony;
        const double hi = 1.0 - surface.shading_toony;
        const double width = std::max(hi - lo, static_cast<double>(MTOON_LINEARSTEP_MIN_WIDTH));
        return Saturate((shading - lo) / width) * light.shadow_attenuation;
    }

    // 仕様 litColor、shadeColor: 直接光 = 光の色 × mix(shade, lit, shading)。
    Double3 DirectLight(const MToonSurface& surface, const MToonLight& light)
    {
        const Double3 color = Mix(Widen(surface.shade_color), Widen(surface.lit_color), ShadingFactor(surface, light));
        return {color.x * light.color.x, color.y * light.color.y, color.z * light.color.z};
    }

    // 仕様 giEqualizationFactor: 法線の向きの GI と、上下の平均の GI を混ぜ、Lit の色を掛ける。
    Double3 GlobalIllumination(const MToonSurface& surface, const MToonSh9& sh9)
    {
        const V3 up = Irradiance(sh9, {0, 1, 0});
        const V3 down = Irradiance(sh9, {0, -1, 0});
        const V3 uniform{(up.x + down.x) / 2, (up.y + down.y) / 2, (up.z + down.z) / 2};
        const Double3 gi = Mix(Irradiance(sh9, Widen(surface.normal)), uniform, surface.gi_equalization);
        return {gi.x * surface.lit_color.x, gi.y * surface.lit_color.y, gi.z * surface.lit_color.z};
    }

    // 仕様 parametricRim、matcap、rimLightingMixFactor。
    Double3 Rim(const MToonSurface& surface, const Double3& lighting)
    {
        const double fresnel =
            std::pow(Saturate(1.0 - Dot(Widen(surface.normal), Widen(surface.view)) + surface.rim_lift),
                     surface.rim_fresnel_power);
        const double mix = surface.rim_lighting_mix;
        const auto channel = [&](double matcap, double rim_color, double multiply, double light) {
            return (matcap + rim_color * fresnel) * multiply * (1.0 * (1.0 - mix) + light * mix);
        };
        return {channel(surface.matcap.x, surface.rim_color.x, surface.rim_multiply.x, lighting.x),
                channel(surface.matcap.y, surface.rim_color.y, surface.rim_multiply.y, lighting.y),
                channel(surface.matcap.z, surface.rim_color.z, surface.rim_multiply.z, lighting.z)};
    }

    // 仕様 emissiveFactor。
    Double3 Emission(const MToonSurface& surface)
    {
        return {surface.emission.x, surface.emission.y, surface.emission.z};
    }

    // 仕様 normalTexture: タンジェント空間の法線を TBN でワールドへ（xy に scale）。
    Double3 ApplyNormalMap(const MToonNormalMapInput& input)
    {
        const double tx = (static_cast<double>(input.sampled.x) * 2.0 - 1.0) * input.scale;
        const double ty = (static_cast<double>(input.sampled.y) * 2.0 - 1.0) * input.scale;
        const double tz = static_cast<double>(input.sampled.z) * 2.0 - 1.0;
        const V3 t = Widen(input.tangent);
        const V3 b = Widen(input.bitangent);
        const V3 n = Widen(input.normal);
        const V3 v{t.x * tx + b.x * ty + n.x * tz, t.y * tx + b.y * ty + n.y * tz, t.z * tx + b.z * ty + n.z * tz};
        const double length = std::sqrt(Dot(v, v));
        return {v.x / length, v.y / length, v.z / length};
    }

    Double3 Shade(const MToonShadeInput& input)
    {
        const Double3 direct = DirectLight(input.surface, input.light);
        const Double3 gi = GlobalIllumination(input.surface, input.sh9);
        const Double3 lighting{direct.x + gi.x, direct.y + gi.y, direct.z + gi.z};
        const Double3 rim = Rim(input.surface, lighting);
        const Double3 emission = Emission(input.surface);
        return {direct.x + gi.x + rim.x + emission.x, direct.y + gi.y + rim.y + emission.y,
                direct.z + gi.z + rim.z + emission.z};
    }
}
