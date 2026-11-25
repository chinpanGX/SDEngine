#pragma once

#include <cstdint>

#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"

namespace SDEngine::RenderPipeline
{
    // 露出のモード（FR-PP-03）。値は Shaders/PostProcess/ExposureAdapt.hlsl と合わせる。
    enum class ExposureMode : int32_t
    {
        Fixed = 0,
        Automatic = 1,
        PhysicalCamera = 2,
    };

    // 測光のモード。値は RenderPipeline/Exposure.h の ComputeMeteringWeight と合わせる。
    enum class ExposureMeteringMode : int32_t
    {
        Average = 0,
        Spot = 1,
        CenterWeighted = 2,
    };

    // 測光に使う輝度の取り方。今は Automatic の値だけを持ち、動作は未実装（輝度の最大値 Max は使わない）。
    enum class ExposureLuminanceSource : int32_t
    {
        LightingBuffer = 0,
        ColorBuffer = 1,
    };

    enum class ExposureAdaptationMode : int32_t
    {
        Fixed = 0,
        Progressive = 1,
    };

    // HDRP の Exposure。項目、既定値、範囲の出典（HDRP 17 のドキュメント）:
    // https://docs.unity3d.com/Packages/com.unity.render-pipelines.high-definition@17.0/manual/Override-Exposure.html
    // Metering の Average、Spot、Center Weighted と Compensation、Limit、Adaptation、Histogram の百分率は動く。
    // Mask、Procedural、Luminance Source、Curve Remapping は値を持つだけで、使うと警告を 1 回だけ出す。
    // 既定のモードは Physical Camera（メインカメラの絞り、シャッター速度、ISO から決める）。
    struct Exposure : VolumeComponent
    {
        EnumParameter<ExposureMode> mode{ExposureMode::PhysicalCamera};
        EnumParameter<ExposureMeteringMode> metering_mode{ExposureMeteringMode::CenterWeighted};
        EnumParameter<ExposureLuminanceSource> luminance_source{ExposureLuminanceSource::ColorBuffer};
        FloatParameter fixed_exposure{10.0f};
        FloatParameter compensation{0.0f};
        FloatParameter limit_min{-1.0f};
        FloatParameter limit_max{14.0f};
        EnumParameter<ExposureAdaptationMode> adaptation_mode{ExposureAdaptationMode::Progressive};
        FloatParameter adaptation_speed_dark_to_light{3.0f};
        FloatParameter adaptation_speed_light_to_dark{1.0f};
        ClampedFloatParameter histogram_percentage_low{40.0f, 0.0f, 100.0f};
        ClampedFloatParameter histogram_percentage_high{90.0f, 0.0f, 100.0f};

        // 値を持つだけの項目。
        BoolParameter use_curve_remapping{false};
        BoolParameter use_mask{false};
        BoolParameter use_procedural_mask{false};
    };
}
