#pragma once

#include <cstdint>

#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"

namespace SDEngine::RenderPipeline
{
    // Tonemapping のモード。値は Shaders/PostProcess/Tonemapping.hlsli と合わせる。
    enum class TonemappingMode : int32_t
    {
        None = 0,
        Neutral = 1,
        ACES = 2,
        AgX = 3,
        PbrNeutral = 4,
    };

    // HDR 出力のときの Neutral の範囲の縮め方。値は URP の HDRRangeReduction と合わせる。
    enum class NeutralRangeReductionMode : int32_t
    {
        Reinhard = 1,
        BT2390 = 2,
    };

    // HDR 出力のときの ACES の上限。値は URP の HDRRangeReduction と合わせる。
    enum class HDRACESPreset : int32_t
    {
        ACES1000Nits = 3,
        ACES2000Nits = 4,
        ACES4000Nits = 5,
    };

    // URP の Tonemapping。AgX は、公開されている式（Tonemapping.hlsli の AgxTonemap）。
    // 項目と既定値の出典は Unity 6.7 の URP のドキュメント。フィールドは URP と同じ順に並べる。
    struct Tonemapping : VolumeComponent
    {
        EnumParameter<TonemappingMode> mode{TonemappingMode::None};

        // shortcut: 以下の 6 つ（HDR の範囲の縮め方、ACES の上限、AgX の調整、色相のずれ、Paper White と明るさの
        // 上限の自動検出）は、URP と同じ名前で持つだけで、描画は読まない。HDR 出力と AgX を URP に寄せるときに使う。
        // 型情報の名前は ToCamelCase が大文字をそのまま残すので、neutralHDRRangeReductionMode になる。
        EnumParameter<NeutralRangeReductionMode> neutral_HDR_range_reduction_mode{NeutralRangeReductionMode::BT2390};
        EnumParameter<HDRACESPreset> aces_preset{HDRACESPreset::ACES1000Nits};
        ClampedFloatParameter agx_contrast{1.193f, 0.5f, 3.0f};
        ClampedFloatParameter agx_mid_grey{0.18f, 0.10f, 0.30f};
        ClampedFloatParameter hue_shift_amount{0.0f, 0.0f, 1.0f};
        BoolParameter detect_paper_white{false};

        // HDR 出力の項目（単位は nit）。出力が HDR10 か scRGB のときに、Final が使う。
        FloatParameter paper_white{300.0f};
        BoolParameter detect_brightness_limits{true};
        FloatParameter min_nits{0.005f};
        FloatParameter max_nits{1000.0f};

        [[nodiscard]] bool IsActive() const override
        {
            return VolumeComponent::IsActive() && this->mode.value != TonemappingMode::None;
        }
    };
}
