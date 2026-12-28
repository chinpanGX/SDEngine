#pragma once

#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"

namespace SDEngine::RenderPipeline
{
    // Panini Projection。項目、既定値、範囲は、Unity の URP 17.7.0（Unity 6.7）の Panini Projection に合わせた。
    struct PaniniProjection : VolumeComponent
    {
        ClampedFloatParameter distance{0.0f, 0.0f, 1.0f};
        ClampedFloatParameter crop_to_fit{1.0f, 0.0f, 1.0f};

        // URP と同じ: Distance が 0 より大きいときだけ効く。
        [[nodiscard]] bool IsActive() const override
        {
            return VolumeComponent::IsActive() && this->distance.value > 0.0f;
        }
    };
}
