#pragma once

#include <cstdint>

#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"

namespace SDEngine::RenderPipeline
{
    // 被写界深度の方式（URP の DepthOfFieldMode）。値は URP と同じ。
    enum class DepthOfFieldMode : int32_t
    {
        Off = 0,
        Gaussian = 1,
        Bokeh = 2,
    };

    // URP の Depth Of Field。URP 17.7.0（Unity 6.7）のソースで確かめた（2026-11-29）。
    // Unity-Technologies/Graphics の com.unity.render-pipelines.universal:
    //   Runtime/Overrides/DepthOfField.cs（項目、既定値、範囲）
    //   Runtime/Passes/PostProcessPass.cs（CoC の係数、ぼかしの半径）
    //   Shaders/PostProcessing/GaussianDepthOfField.shader、BokehDepthOfField.shader（ぼかし方）
    //
    // Bokeh の焦点距離とフォーカス距離は、URP と同じくこのオーバーライドの値を使う（カメラの物理の値は使わない）。
    // 整数の項目（Blade Count）は、整数のパラメータの型がまだ無いので、実数で持って丸める。
    struct DepthOfField : VolumeComponent
    {
        EnumParameter<DepthOfFieldMode> mode{DepthOfFieldMode::Off};
        MinFloatParameter gaussian_start{10.0f, 0.0f};
        MinFloatParameter gaussian_end{30.0f, 0.0f};
        ClampedFloatParameter gaussian_max_radius{1.0f, 0.5f, 1.5f};
        BoolParameter high_quality_sampling{false};
        MinFloatParameter focus_distance{10.0f, 0.1f};
        ClampedFloatParameter aperture{5.6f, 1.0f, 32.0f};
        ClampedFloatParameter focal_length{50.0f, 1.0f, 300.0f};
        ClampedFloatParameter blade_count{5.0f, 3.0f, 9.0f};
        ClampedFloatParameter blade_curvature{1.0f, 0.0f, 1.0f};
        ClampedFloatParameter blade_rotation{0.0f, -180.0f, 180.0f};

        // URP と同じ: Mode が Off 以外のときだけ効く。
        [[nodiscard]] bool IsActive() const override
        {
            return VolumeComponent::IsActive() && this->mode.value != DepthOfFieldMode::Off;
        }
    };
}
