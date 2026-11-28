#pragma once

#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"

namespace SDEngine::RenderPipeline
{
    // URP の Channel Mixer。各出力チャンネルに入力 R、G、B を混ぜる割合（%。-200 から 200。既定は単位行列）。
    struct ChannelMixer : VolumeComponent
    {
        ClampedFloatParameter red_out_red_in{100.0f, -200.0f, 200.0f};
        ClampedFloatParameter red_out_green_in{0.0f, -200.0f, 200.0f};
        ClampedFloatParameter red_out_blue_in{0.0f, -200.0f, 200.0f};
        ClampedFloatParameter green_out_red_in{0.0f, -200.0f, 200.0f};
        ClampedFloatParameter green_out_green_in{100.0f, -200.0f, 200.0f};
        ClampedFloatParameter green_out_blue_in{0.0f, -200.0f, 200.0f};
        ClampedFloatParameter blue_out_red_in{0.0f, -200.0f, 200.0f};
        ClampedFloatParameter blue_out_green_in{0.0f, -200.0f, 200.0f};
        ClampedFloatParameter blue_out_blue_in{100.0f, -200.0f, 200.0f};

        [[nodiscard]] bool IsActive() const override
        {
            return VolumeComponent::IsActive() &&
                   (this->red_out_red_in.value != 100.0f || this->red_out_green_in.value != 0.0f ||
                    this->red_out_blue_in.value != 0.0f || this->green_out_red_in.value != 0.0f ||
                    this->green_out_green_in.value != 100.0f || this->green_out_blue_in.value != 0.0f ||
                    this->blue_out_red_in.value != 0.0f || this->blue_out_green_in.value != 0.0f ||
                    this->blue_out_blue_in.value != 100.0f);
        }
    };
}
