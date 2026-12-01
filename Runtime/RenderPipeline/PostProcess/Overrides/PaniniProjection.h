#pragma once

#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"

namespace SDEngine::RenderPipeline
{
    // URP の Panini Projection。URP 17.7.0（Unity 6.7）のソースで確かめた（2026-11-29）。
    // Unity-Technologies/Graphics の com.unity.render-pipelines.universal:
    //   Runtime/Overrides/PaniniProjection.cs（項目、既定値、範囲）
    //   Runtime/Passes/PostProcessPass.cs（画面の広がりと、はみ出しを切る倍率）
    //   Shaders/PostProcessing/PaniniProjection.shader（読む位置の式）
    struct PaniniProjection : VolumeComponent
    {
        ClampedFloatParameter distance{0.0f, 0.0f, 1.0f};
        ClampedFloatParameter crop_to_fit{1.0f, 0.0f, 1.0f};

        // URP と同じ: Distance が 0 より大きいときだけ効く。
        [[nodiscard]] bool IsActive() const override
        {
            return VolumeComponent::IsActive() && this->distance.value > 0.0f;
        }
    };
}
