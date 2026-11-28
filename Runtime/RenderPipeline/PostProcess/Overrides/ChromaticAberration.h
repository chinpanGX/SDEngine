#pragma once

#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"

namespace SDEngine::RenderPipeline
{
    // URP の Chromatic Aberration。出典は Unity 6.7 の URP のドキュメント。
    struct ChromaticAberration : VolumeComponent
    {
        ClampedFloatParameter intensity{0.0f, 0.0f, 1.0f};

        [[nodiscard]] bool IsActive() const override
        {
            return VolumeComponent::IsActive() && this->intensity.value > 0.0f;
        }
    };
}
