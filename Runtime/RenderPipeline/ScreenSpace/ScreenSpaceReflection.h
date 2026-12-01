#pragma once

#include <cstdint>

#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"

namespace SDEngine::RenderPipeline
{
    // SSR を何に掛けるか。描くのは不透明だけ（OpaquesAndTransparents も不透明だけに掛ける）。
    enum class ScreenSpaceReflectionMode : int32_t
    {
        Disabled = 0,
        OpaquesOnly = 1,
        OpaquesAndTransparents = 2,
    };

    // URP の Screen Space Reflection（Volume のオーバーライド）。項目、既定値、範囲の出典は Unity 6.7 の
    // ドキュメント（2026-11-29 に取得）。
    // https://docs.unity.com/en-us/engine/6000.7/manual/lighting-overview/lighting/reflection-probes/ssr/ssr-volume-reference
    // 性能の段（Performance Preset）、解像度、ぼかし、時間方向のフィルタなどの項目は、まだ持たない（全解像度で、
    // HZB をたどる方式に固定）。
    struct ScreenSpaceReflection : VolumeComponent
    {
        EnumParameter<ScreenSpaceReflectionMode> mode{ScreenSpaceReflectionMode::OpaquesOnly};
        ClampedFloatParameter reflection_strength{1.0f, 0.0f, 1.0f};
        // ドキュメントに範囲が無いので、下限だけを置く。
        MinFloatParameter max_ray_steps{64.0f, 1.0f};
        ClampedFloatParameter object_thickness{0.01f, 0.0f, 1.0f};
        ClampedFloatParameter minimum_smoothness{0.05f, 0.0f, 1.0f};
        ClampedFloatParameter smoothness_fade_start{0.1f, 0.0f, 1.0f};
        ClampedFloatParameter screen_edge_fade_distance{0.2f, 0.0f, 1.0f};
        ClampedFloatParameter normal_fade{0.0f, 0.0f, 1.0f};

        // URP では Renderer Feature を足さなければ効かないので、どの Volume も上書きしていなければ効かない
        // （既定の値だけでは、前のシーンの見た目を変えない）。
        [[nodiscard]] bool IsActive() const override
        {
            return VolumeComponent::IsActive() && this->HasAnyOverride() &&
                   this->mode.value != ScreenSpaceReflectionMode::Disabled && this->reflection_strength.value > 0.0f;
        }
    };
}
