#include "pch.h"

#include "RenderPipeline/Upscale/UpscaleSettings.h"

#include <algorithm>
#include <cmath>

namespace SDEngine::RenderPipeline
{
    namespace
    {
        float ClampRenderScale(float render_scale) noexcept
        {
            // NaN は 1.0（アップスケールしない）に寄せる。
            if (std::isnan(render_scale))
            {
                return kMaxRenderScale;
            }
            return std::clamp(render_scale, kMinRenderScale, kMaxRenderScale);
        }

        uint32_t ScaleToEven(uint32_t size, float scale) noexcept
        {
            const double half = std::round(static_cast<double>(size) * scale * 0.5);
            return std::max<uint32_t>(2, static_cast<uint32_t>(half) * 2);
        }
    }

    Uint2 ComputeInternalResolution(Uint2 output, float render_scale) noexcept
    {
        const float scale = ClampRenderScale(render_scale);
        if (!IsUpscaling(scale))
        {
            return output;
        }
        return Uint2{ScaleToEven(output.x, scale), ScaleToEven(output.y, scale)};
    }

    bool IsUpscaling(float render_scale) noexcept
    {
        return ClampRenderScale(render_scale) < kMaxRenderScale;
    }
}
