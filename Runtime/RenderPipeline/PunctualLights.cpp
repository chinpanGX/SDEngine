#include "pch.h"

#include "RenderPipeline/PunctualLights.h"

#include <algorithm>
#include <cmath>

namespace SDEngine::RenderPipeline
{
    namespace
    {
        constexpr float PI = 3.14159265358979f;
        constexpr float DEGREES_TO_RADIANS = PI / 180.0f;
    }

    float LumensToCandela(float lumens) noexcept
    {
        return lumens / (4.0f * PI);
    }

    float DistanceAttenuation(float distance, float range) noexcept
    {
        const float squared = std::max(distance * distance, 1e-4f);
        const float ratio = distance / std::max(range, 1e-4f);
        const float ratio2 = ratio * ratio;
        const float window = std::clamp(1.0f - ratio2 * ratio2, 0.0f, 1.0f);
        return window * window / squared;
    }

    float SpotAttenuation(float cos_angle, float spot_angle_scale, float spot_angle_offset) noexcept
    {
        const float fade = std::clamp(cos_angle * spot_angle_scale + spot_angle_offset, 0.0f, 1.0f);
        return fade * fade;
    }

    uint32_t PackPunctualLights(const RenderScene& scene, std::span<PunctualLightGpu> out)
    {
        uint32_t count = 0;
        for (const RenderLight& light : scene.lights)
        {
            if (light.type == RenderLightType::Directional)
            {
                continue;
            }
            if (count >= out.size())
            {
                break;
            }
            PunctualLightGpu& gpu = out[count];
            gpu = {};
            gpu.position = light.position;
            gpu.range = light.range;
            const float candela = LumensToCandela(light.intensity);
            gpu.radiance = {light.color.x * candela, light.color.y * candela, light.color.z * candela};
            if (light.type == RenderLightType::Spot)
            {
                gpu.type = PUNCTUAL_LIGHT_SPOT;
                // to_light は面から光源へ向く単位ベクトル（-forward）。Spot の向きは forward。
                gpu.spot_direction = {-light.to_light.x, -light.to_light.y, -light.to_light.z};
                const float outer_angle = std::clamp(light.spot_angle, 1.0f, 179.0f);
                const float inner_angle = std::clamp(light.inner_spot_angle, 0.0f, outer_angle);
                const float cos_outer = std::cos(outer_angle * 0.5f * DEGREES_TO_RADIANS);
                const float cos_inner = std::cos(inner_angle * 0.5f * DEGREES_TO_RADIANS);
                gpu.cos_outer_angle = cos_outer;
                gpu.spot_angle_scale = 1.0f / std::max(cos_inner - cos_outer, 1e-4f);
                gpu.spot_angle_offset = -cos_outer * gpu.spot_angle_scale;
            }
            else
            {
                gpu.type = PUNCTUAL_LIGHT_POINT;
                gpu.spot_angle_scale = 0.0f;
                gpu.spot_angle_offset = 1.0f;
            }
            ++count;
        }
        return count;
    }

    LightSphere ComputeLightBoundingSphere(const PunctualLightGpu& light, const Matrix4x4& view) noexcept
    {
        if (light.type != PUNCTUAL_LIGHT_SPOT)
        {
            return {.center = TransformPoint(light.position, view), .radius = light.range};
        }
        const float cos_squared = light.cos_outer_angle * light.cos_outer_angle;
        float distance = 0.0f;
        float radius = 0.0f;
        if (light.cos_outer_angle > 0.0f && cos_squared > 0.5f)
        {
            // 半角が 45 度より狭い: 頂点と底面の縁を通る球。
            distance = light.range / (2.0f * cos_squared);
            radius = distance;
        }
        else if (light.cos_outer_angle > 0.0f)
        {
            // 広い: 底面の中心の球。
            const float sin_outer = std::sqrt(std::max(1.0f - cos_squared, 0.0f));
            distance = light.range;
            radius = light.range * sin_outer / light.cos_outer_angle;
        }
        else
        {
            // 半角が 90 度以上: 頂点を中心にした range の球で囲む。
            radius = light.range;
        }
        const Float3 center = {light.position.x + light.spot_direction.x * distance,
                               light.position.y + light.spot_direction.y * distance,
                               light.position.z + light.spot_direction.z * distance};
        return {.center = TransformPoint(center, view), .radius = radius};
    }

    bool SphereIntersectsBounds(const LightSphere& sphere, const Float3& min, const Float3& max) noexcept
    {
        const float dx = std::max({min.x - sphere.center.x, 0.0f, sphere.center.x - max.x});
        const float dy = std::max({min.y - sphere.center.y, 0.0f, sphere.center.y - max.y});
        const float dz = std::max({min.z - sphere.center.z, 0.0f, sphere.center.z - max.z});
        return dx * dx + dy * dy + dz * dz <= sphere.radius * sphere.radius;
    }
}
