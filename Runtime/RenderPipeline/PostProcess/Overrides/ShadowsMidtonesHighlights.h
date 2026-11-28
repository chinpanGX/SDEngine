#pragma once

#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"

namespace SDEngine::RenderPipeline
{
    // URP の Shadows, Midtones, Highlights。輝度で 3 つの領域に分け、それぞれに色を掛ける。
    struct ShadowsMidtonesHighlights : VolumeComponent
    {
        Vector4Parameter shadows{Vector4{1.0f, 1.0f, 1.0f, 0.0f}};
        Vector4Parameter midtones{Vector4{1.0f, 1.0f, 1.0f, 0.0f}};
        Vector4Parameter highlights{Vector4{1.0f, 1.0f, 1.0f, 0.0f}};
        MinFloatParameter shadows_start{0.0f, 0.0f};
        MinFloatParameter shadows_end{0.3f, 0.0f};
        MinFloatParameter highlights_start{0.55f, 0.0f};
        MinFloatParameter highlights_end{1.0f, 0.0f};

        [[nodiscard]] bool IsActive() const override
        {
            constexpr Vector4 DEFAULT{1.0f, 1.0f, 1.0f, 0.0f};
            return VolumeComponent::IsActive() &&
                   (!(this->shadows.value == DEFAULT) || !(this->midtones.value == DEFAULT) ||
                    !(this->highlights.value == DEFAULT));
        }
    };
}
