#pragma once

#include <cstdint>

#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"

namespace SDEngine::RenderPipeline
{
    // 速度の元（URP の MotionBlurMode）。値は URP と同じ。
    enum class MotionBlurMode : int32_t
    {
        CameraOnly = 0,
        CameraAndObjects = 1,
    };

    // 集める点の数（URP の MotionBlurQuality）。片側に Low は 2 点、Medium は 3 点、High は 4 点。
    enum class MotionBlurQuality : int32_t
    {
        Low = 0,
        Medium = 1,
        High = 2,
    };

    // URP の Motion Blur。URP 17.7.0（Unity 6.7）のソースで確かめた（2026-11-29）。
    // Unity-Technologies/Graphics の com.unity.render-pipelines.universal:
    //   Runtime/Overrides/MotionBlur.cs（項目、既定値、範囲）
    //   Shaders/PostProcessing/CameraMotionBlur.shader（速度の求め方、集め方）
    struct MotionBlur : VolumeComponent
    {
        EnumParameter<MotionBlurMode> mode{MotionBlurMode::CameraOnly};
        EnumParameter<MotionBlurQuality> quality{MotionBlurQuality::Low};
        ClampedFloatParameter intensity{0.0f, 0.0f, 1.0f};
        ClampedFloatParameter clamp{0.05f, 0.0f, 0.2f};

        // URP と同じ: Intensity が 0 より大きいときだけ効く。
        [[nodiscard]] bool IsActive() const override
        {
            return VolumeComponent::IsActive() && this->intensity.value > 0.0f;
        }
    };
}
