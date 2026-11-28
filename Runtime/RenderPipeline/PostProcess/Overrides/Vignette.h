#pragma once

#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"

namespace SDEngine::RenderPipeline
{
    // URP の Vignette。項目、既定値、範囲の出典（Unity 6.7 の URP のドキュメント）:
    // https://docs.unity3d.com/6000.7/Documentation/Manual/urp/post-processing-vignette.html
    struct Vignette : VolumeComponent
    {
        ColorParameter color{Color{0.0f, 0.0f, 0.0f, 1.0f}, false, false};
        Vector2Parameter center{Vector2{0.5f, 0.5f}};
        ClampedFloatParameter intensity{0.0f, 0.0f, 1.0f};
        ClampedFloatParameter smoothness{0.2f, 0.01f, 1.0f};
        BoolParameter rounded{false};

        [[nodiscard]] bool IsActive() const override
        {
            return VolumeComponent::IsActive() && this->intensity.value > 0.0f;
        }
    };
}
