#pragma once

#include <cstdint>

#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"

namespace SDEngine::RenderPipeline
{
    // SSAO の方式。描くのは GTAO だけ（Ssao を選んでも GTAO で描く）。
    enum class AmbientOcclusionMode : int32_t
    {
        Ssao = 0,
        Gtao = 1,
    };

    // URP の Screen Space Ambient Occlusion（Volume のオーバーライド）。項目、既定値、範囲の出典は URP の
    // ScreenSpaceAmbientOcclusionVolumeOverride（2026-11-29 に取得）。
    // https://github.com/Unity-Technologies/Graphics/blob/master/Packages/com.unity.render-pipelines.universal/Runtime/Overrides/ScreenSpaceAmbientOcclusionVolumeOverride.cs
    // 品質の段（quality）と、サンプル数、ぼかし、時間方向のフィルタなどの細かい項目は、まだ持たない（GTAO の
    // 方向と段の数は固定）。
    struct ScreenSpaceAmbientOcclusion : VolumeComponent
    {
        EnumParameter<AmbientOcclusionMode> mode{AmbientOcclusionMode::Gtao};
        MinFloatParameter intensity{0.4f, 0.0f};
        // ワールドの単位（m）の探す半径。
        ClampedFloatParameter radius{0.3f, 0.01f, 5.0f};
        // 直接光に AO を掛ける強さ（0 なら間接光だけに掛ける）。
        ClampedFloatParameter direct_lighting_strength{0.25f, 0.0f, 1.0f};
        // カメラからこの距離（m）より遠い画素には掛けない。
        MinFloatParameter falloff_distance{100.0f, 0.0f};

        // URP では Renderer Feature を足さなければ効かないので、どの Volume も上書きしていなければ効かない
        // （既定の値だけでは、前のシーンの見た目を変えない）。
        [[nodiscard]] bool IsActive() const override
        {
            return VolumeComponent::IsActive() && this->HasAnyOverride() && this->intensity.value > 0.0f &&
                   this->radius.value > 0.0f && this->falloff_distance.value > 0.0f;
        }
    };
}
