#pragma once

#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"

namespace SDEngine::RenderPipeline
{
    // URP の Chromatic Aberration。出典（Unity 6.7 の URP のドキュメント）:
    // https://docs.unity3d.com/6000.7/Documentation/Manual/urp/post-processing-chromatic-aberration.html
    struct ChromaticAberration : VolumeComponent
    {
        ClampedFloatParameter intensity{0.0f, 0.0f, 1.0f};

        [[nodiscard]] bool IsActive() const override
        {
            return VolumeComponent::IsActive() && this->intensity.value > 0.0f;
        }
    };
}
