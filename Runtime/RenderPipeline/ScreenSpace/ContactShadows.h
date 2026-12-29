#pragma once

#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"

namespace SDEngine::RenderPipeline
{
    // HDRP の Contact Shadows に当たる Volume のオーバーライド。項目の名前と意味は、HDRP 17 のマニュアルの
    // Contact Shadows のオーバーライドの項（Enable、Length、Opacity）に合わせる。既定値と範囲の数値は、公開の資料
    // では確かめていない。
    // 対象は Directional ライト 1 つだけ。歩数（16）は固定で、sampleCount、rayBias、thickness などの細かい項目は
    // 持たない。
    struct ContactShadows : VolumeComponent
    {
        BoolParameter enable{false};
        // 1 で接地部を完全に影にする。0 で効かない。
        ClampedFloatParameter opacity{1.0f, 0.0f, 1.0f};
        // 深度バッファの上を光の向きへたどる長さ（m）。
        ClampedFloatParameter length{0.15f, 0.0f, 1.0f};

        [[nodiscard]] bool IsActive() const override
        {
            return VolumeComponent::IsActive() && this->enable.value && this->opacity.value > 0.0f;
        }
    };
}
