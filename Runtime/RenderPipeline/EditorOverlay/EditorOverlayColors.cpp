#include "pch.h"

#include "RenderPipeline/EditorOverlay/EditorOverlayColors.h"

#include <cmath>

namespace SDEngine::RenderPipeline
{
    namespace
    {
        float SrgbToLinear(float value) noexcept
        {
            return value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
        }
    }

    std::array<float, 4> ToTargetColor(const OverlayColor8& color,
                                       RenderHardwareInterface::Format target_format) noexcept
    {
        std::array<float, 4> result = {static_cast<float>(color.r) / 255.0f, static_cast<float>(color.g) / 255.0f,
                                       static_cast<float>(color.b) / 255.0f, static_cast<float>(color.a) / 255.0f};
        if (target_format == RenderHardwareInterface::Format::Rgba8UnormSrgb)
        {
            result[0] = SrgbToLinear(result[0]);
            result[1] = SrgbToLinear(result[1]);
            result[2] = SrgbToLinear(result[2]);
        }
        return result;
    }
}
