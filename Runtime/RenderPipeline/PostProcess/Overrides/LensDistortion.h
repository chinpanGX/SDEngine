#pragma once

#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"

namespace SDEngine::RenderPipeline
{
    // Lens Distortion。項目、既定値、範囲は、Unity 6.7 の URP の Lens Distortion に合わせた。
    struct LensDistortion : VolumeComponent
    {
        ClampedFloatParameter intensity{0.0f, -1.0f, 1.0f};
        ClampedFloatParameter x_multiplier{1.0f, 0.0f, 1.0f};
        ClampedFloatParameter y_multiplier{1.0f, 0.0f, 1.0f};
        Vector2Parameter center{Vector2{0.5f, 0.5f}};
        ClampedFloatParameter scale{1.0f, 0.01f, 5.0f};

        // URP と同じ: Intensity が 0 でなく、X と Y の倍率のどちらかが 0 より大きいとき。
        [[nodiscard]] bool IsActive() const override
        {
            return VolumeComponent::IsActive() && this->intensity.value != 0.0f &&
                   (this->x_multiplier.value > 0.0f || this->y_multiplier.value > 0.0f);
        }
    };
}
