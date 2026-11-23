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

    // URP の Tonemapping。AgX は FR-PP-07 まで None と同じ動作（警告を 1 回だけ出す）。
    struct Tonemapping : VolumeComponent
    {
        EnumParameter<TonemappingMode> mode{TonemappingMode::None};

        [[nodiscard]] bool IsActive() const override
        {
            return VolumeComponent::IsActive() && this->mode.value != TonemappingMode::None;
        }
    };
}
