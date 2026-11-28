#pragma once

#include <cstdint>

#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"

namespace SDEngine::RenderPipeline
{
    // フレアを描く解像度（URP の Resolution）。値は宣言の順に 0 から明示する（URP の値は、割る数の 2、4、8）。
    enum class ScreenSpaceLensFlareResolution : int32_t
    {
        Half = 0,
        Quarter = 1,
        Eighth = 2,
    };

    // URP の Screen Space Lens Flare。項目、既定値、範囲は URP 17.7.0（Unity 6.7）のソースで確かめた（2026-11-27）。
    // Unity-Technologies/Graphics の com.unity.render-pipelines.universal:
    //   Runtime/Overrides/ScreenSpaceLensFlare.cs（項目、既定値、範囲）
    //   Runtime/Passes/PostProcess/LensFlareScreenSpacePostProcessPass.cs（描く大きさ、読む Bloom の段）
    //   Shaders/PostProcessing/LensFlareScreenSpace.shader（重ね方、ストリーク）
    // com.unity.render-pipelines.core:
    //   Runtime/PostProcessing/LensFlareCommonSRP.cs（値の換算）
    //   Runtime/PostProcessing/Shaders/LensFlareScreenSpaceCommon.hlsl（読む位置の式）
    // 説明のページ（リダイレクト先。中身は取っていない）:
    // https://docs.unity.com/en-us/engine/6000.7/manual/visual-effects/lens-flares/lens-flare/reference-screen-space
    //
    // Bloom が効いていないとき（同じ版の Runtime/PostProcess.cs、Runtime/Passes/PostProcess/BloomPostProcessPass.cs、
    // Runtime/Passes/PostProcess/UberPostProcessPass.cs）: Lens Flare が効くなら Bloom の縮小と引き伸ばしは動き、
    // Uber は Lens Flare の Intensity を Bloom の強さとして合成する。
    //
    // 整数の項目（Bloom Mip、Samples）は、整数のパラメータの型がまだ無いので、実数で持って丸める。
    struct ScreenSpaceLensFlare : VolumeComponent
    {
        MinFloatParameter intensity{0.0f, 0.0f};
        ColorParameter tint_color{Color{1.0f, 1.0f, 1.0f, 1.0f}, false, false};
        ClampedFloatParameter bloom_mip{1.0f, 0.0f, 5.0f};
        MinFloatParameter first_flare_intensity{1.0f, 0.0f};
        MinFloatParameter secondary_flare_intensity{1.0f, 0.0f};
        MinFloatParameter warped_flare_intensity{1.0f, 0.0f};
        Vector2Parameter warped_flare_scale{Vector2{1.0f, 1.0f}};
        ClampedFloatParameter samples{1.0f, 1.0f, 3.0f};
        ClampedFloatParameter sample_dimmer{0.5f, 0.1f, 1.0f};
        ClampedFloatParameter vignette_effect{1.0f, 0.0f, 1.0f};
        ClampedFloatParameter starting_position{1.25f, 1.0f, 3.0f};
        ClampedFloatParameter scale{1.5f, 1.0f, 4.0f};
        MinFloatParameter streaks_intensity{0.0f, 0.0f};
        ClampedFloatParameter streaks_length{0.5f, 0.0f, 1.0f};
        FloatParameter streaks_orientation{0.0f};
        ClampedFloatParameter streaks_threshold{0.25f, 0.0f, 1.0f};
        EnumParameter<ScreenSpaceLensFlareResolution> resolution{ScreenSpaceLensFlareResolution::Quarter};
        ClampedFloatParameter chromatic_aberration_intensity{0.5f, 0.0f, 1.0f};

        // URP と同じ: Intensity が 0 より大きいときだけ効く。
        [[nodiscard]] bool IsActive() const override
        {
            return VolumeComponent::IsActive() && this->intensity.value > 0.0f;
        }
    };
}
