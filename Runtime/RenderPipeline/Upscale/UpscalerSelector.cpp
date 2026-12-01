#include "pch.h"

#include "RenderPipeline/Upscale/UpscalerSelector.h"

namespace SDEngine::RenderPipeline
{
    bool IsUpscalerAvailable(UpscalerKind kind, const UpscalerEnvironment& environment) noexcept
    {
        switch (kind)
        {
        case UpscalerKind::TemporalAntiAliasingUpscale:
            return true;
        case UpscalerKind::Fsr:
            return environment.has_fsr_sdk;
        case UpscalerKind::Dlss:
            return environment.has_dlss_sdk && environment.gpu_vendor == GpuVendor::Nvidia;
        case UpscalerKind::Xess:
            return environment.has_xess_sdk;
        }
        return false;
    }

    UpscalerKind SelectUpscaler(std::span<const UpscalerKind> priority, const UpscalerEnvironment& environment) noexcept
    {
        for (const UpscalerKind kind : priority)
        {
            if (IsUpscalerAvailable(kind, environment))
            {
                return kind;
            }
        }
        return UpscalerKind::TemporalAntiAliasingUpscale;
    }
}
