#pragma once

#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"

namespace SDEngine::RenderPipeline
{
    // URP の Lift, Gamma, Gain。xyz が色、w が明るさのずれ（トラックボール）。既定は (1, 1, 1, 0)。
    struct LiftGammaGain : VolumeComponent
    {
        Vector4Parameter lift{Vector4{1.0f, 1.0f, 1.0f, 0.0f}};
        Vector4Parameter gamma{Vector4{1.0f, 1.0f, 1.0f, 0.0f}};
        Vector4Parameter gain{Vector4{1.0f, 1.0f, 1.0f, 0.0f}};

        [[nodiscard]] bool IsActive() const override
        {
            constexpr Vector4 DEFAULT{1.0f, 1.0f, 1.0f, 0.0f};
            return VolumeComponent::IsActive() && (!(this->lift.value == DEFAULT) || !(this->gamma.value == DEFAULT) ||
                                                   !(this->gain.value == DEFAULT));
        }
    };
}
