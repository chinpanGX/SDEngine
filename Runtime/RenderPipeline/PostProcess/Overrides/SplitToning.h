#pragma once

#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"

namespace SDEngine::RenderPipeline
{
    // URP の Split Toning。影とハイライトに色を乗せる。Balance は -100 から 100。
    struct SplitToning : VolumeComponent
    {
        ColorParameter shadows{Color{0.5f, 0.5f, 0.5f, 1.0f}, false, false};
        ColorParameter highlights{Color{0.5f, 0.5f, 0.5f, 1.0f}, false, false};
        ClampedFloatParameter balance{0.0f, -100.0f, 100.0f};

        [[nodiscard]] bool IsActive() const override
        {
            constexpr Color GRAY{0.5f, 0.5f, 0.5f, 1.0f};
            return VolumeComponent::IsActive() && (!(this->shadows.value == GRAY) || !(this->highlights.value == GRAY));
        }
    };
}
