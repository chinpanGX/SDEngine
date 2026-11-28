#pragma once

#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"

namespace SDEngine::RenderPipeline
{
    // URP の Color Lookup。Uber のあとに、sRGB のガンマ空間で 2D ストリップの LUT（幅 = 高さ^2）を引く。
    // Contribution は元の色との混ぜ合わせ（0 から 1）。
    struct ColorLookup : VolumeComponent
    {
        TextureParameter texture{};
        ClampedFloatParameter contribution{1.0f, 0.0f, 1.0f};

        [[nodiscard]] bool IsActive() const override
        {
            return VolumeComponent::IsActive() && !(this->texture.value == AssetRef{}) &&
                   this->contribution.value > 0.0f;
        }
    };
}
