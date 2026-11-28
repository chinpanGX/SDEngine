#pragma once

#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"

namespace SDEngine::RenderPipeline
{
    // URP の Color Adjustments。範囲も URP と同じ。ポストエクスポージャは EV、コントラストと彩度は -100 から
    // 100、色相は度。
    // 項目、既定値、範囲の出典（Unity 6.7 の URP のドキュメント）:
    // https://docs.unity3d.com/6000.7/Documentation/Manual/urp/post-processing-color-adjustments.html
    struct ColorAdjustments : VolumeComponent
    {
        FloatParameter post_exposure{0.0f};
        ClampedFloatParameter contrast{0.0f, -100.0f, 100.0f};
        ColorParameter color_filter{Color{1.0f, 1.0f, 1.0f, 1.0f}, true, false};
        ClampedFloatParameter hue_shift{0.0f, -180.0f, 180.0f};
        ClampedFloatParameter saturation{0.0f, -100.0f, 100.0f};

        [[nodiscard]] bool IsActive() const override
        {
            return VolumeComponent::IsActive() && (this->post_exposure.value != 0.0f || this->contrast.value != 0.0f ||
                                                   !(this->color_filter.value == Color{1.0f, 1.0f, 1.0f, 1.0f}) ||
                                                   this->hue_shift.value != 0.0f || this->saturation.value != 0.0f);
        }
    };
}
