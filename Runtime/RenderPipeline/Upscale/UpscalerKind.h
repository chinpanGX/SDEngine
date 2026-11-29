#pragma once

#include <array>
#include <cstdint>

namespace SDEngine::RenderPipeline
{
    // アップスケーラの方式。値は .renderpipeline の upscalerPriority
    // に整数で保存するので、値を明示し、足すときは後ろ（D-ENG-62）。
    enum class UpscalerKind : int32_t
    {
        TemporalAntiAliasingUpscale = 0,
        Fsr = 1,
        Dlss = 2,
        Xess = 3,
    };

    // upscalerPriority が無いときの既定の並び（DLSS、FSR、XeSS、TAAU）。
    inline constexpr std::array<UpscalerKind, 4> kDefaultUpscalerPriority{
        UpscalerKind::Dlss, UpscalerKind::Fsr, UpscalerKind::Xess, UpscalerKind::TemporalAntiAliasingUpscale};
}
