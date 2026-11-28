#pragma once

#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"

namespace SDEngine::RenderPipeline
{
    // URP の Color Curves。キーが無いカーブは、Master、Red、Green、Blue が y = x、Hue と Saturation と
    // Luminance のカーブが 0.5（効果なし）。横軸は 0 から 1。
    struct ColorCurves : VolumeComponent
    {
        CurveParameter master;
        CurveParameter red;
        CurveParameter green;
        CurveParameter blue;
        CurveParameter hue_vs_hue;
        CurveParameter hue_vs_sat;
        CurveParameter sat_vs_sat;
        CurveParameter lum_vs_sat;

        [[nodiscard]] bool IsActive() const override
        {
            return VolumeComponent::IsActive() &&
                   (!this->master.value.keys.empty() || !this->red.value.keys.empty() ||
                    !this->green.value.keys.empty() || !this->blue.value.keys.empty() ||
                    !this->hue_vs_hue.value.keys.empty() || !this->hue_vs_sat.value.keys.empty() ||
                    !this->sat_vs_sat.value.keys.empty() || !this->lum_vs_sat.value.keys.empty());
        }
    };
}
