#pragma once

#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"

namespace SDEngine::RenderPipeline
{
    // URP の White Balance。Temperature と Tint は -100 から 100。
    // 項目、既定値、範囲の出典は Unity 6.7 の URP のドキュメント。
    struct WhiteBalance : VolumeComponent
    {
        ClampedFloatParameter temperature{0.0f, -100.0f, 100.0f};
        ClampedFloatParameter tint{0.0f, -100.0f, 100.0f};

        [[nodiscard]] bool IsActive() const override
        {
            return VolumeComponent::IsActive() && (this->temperature.value != 0.0f || this->tint.value != 0.0f);
        }
    };
}
