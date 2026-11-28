#pragma once

#include <cstdint>

#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"

namespace SDEngine::RenderPipeline
{
    // Tonemapping のモード（D-PP-06）。値は Shaders/PostProcess/Tonemapping.hlsli と合わせる。
    enum class TonemappingMode : int32_t
    {
        None = 0,
        Neutral = 1,
        ACES = 2,
        AgX = 3,
        PbrNeutral = 4,
    };

    // URP の Tonemapping。AgX は、公開されている式（Tonemapping.hlsli の AgxTonemap。FR-PP-07、D-PP-08）。
    // 項目と既定値の出典（Unity 6.7 の URP のドキュメント）:
    // https://docs.unity3d.com/6000.7/Documentation/Manual/urp/post-processing-tonemapping.html
    struct Tonemapping : VolumeComponent
    {
        EnumParameter<TonemappingMode> mode{TonemappingMode::None};

        // HDR 出力の項目（単位は nit。FR-PP-07）。出力が HDR10 か scRGB のときに、Final が使う。
        FloatParameter paper_white{300.0f};
        FloatParameter min_nits{0.005f};
        FloatParameter max_nits{1000.0f};

        [[nodiscard]] bool IsActive() const override
        {
            return VolumeComponent::IsActive() && this->mode.value != TonemappingMode::None;
        }
    };
}
