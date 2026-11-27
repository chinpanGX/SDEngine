#include "pch.h"

#include "RenderPipeline/Toon/ToonLightInput.h"

namespace SDEngine::RenderPipeline::ToonLightInput
{
    MToonLight Make(const RenderLight& light, const Float3& to_light, float exposure, float shadow_attenuation) noexcept
    {
        const float scale = light.intensity * exposure;
        MToonLight result{};
        result.direction = {to_light.x, to_light.y, to_light.z};
        result.color = {light.color.x * scale, light.color.y * scale, light.color.z * scale};
        result.shadow_attenuation = shadow_attenuation;
        return result;
    }
}
