#pragma once

#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"

namespace SDEngine::RenderPipeline
{
    // HDRP の Contact Shadows（Volume のオーバーライド、FR-RND-09）。項目の名前、既定値、範囲の出典は HDRP の
    // ContactShadows（2026-11-29 に取得）。
    // https://github.com/Unity-Technologies/Graphics/blob/master/Packages/com.unity.render-pipelines.high-definition/Runtime/Lighting/Shadow/ContactShadows.cs
    // 対象は Directional ライト 1
    // つだけ。歩数（16）は固定で、sampleCount、rayBias、thicknessなどの細かい項目は持たない。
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
