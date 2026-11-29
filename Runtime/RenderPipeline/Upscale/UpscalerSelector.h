#pragma once

#include <cstdint>
#include <span>

#include "RenderPipeline/Upscale/UpscalerKind.h"

namespace SDEngine::RenderPipeline
{
    // GPU のベンダー。値を明示し、足すときは後ろ（D-ENG-62）。
    enum class GpuVendor : int32_t
    {
        Other = 0,
        Nvidia = 1,
        Amd = 2,
        Intel = 3,
    };

    // 方式を選ぶときの環境。SDK の有無は、同梱して初期化に成功したかどうか。
    struct UpscalerEnvironment
    {
        GpuVendor gpu_vendor = GpuVendor::Other;
        bool has_dlss_sdk = false;
        bool has_fsr_sdk = false;
        bool has_xess_sdk = false;
    };

    // その環境で方式が使えるか。DLSS は NVIDIA の GPU だけ。FSR と XeSS は SDK があればベンダーを問わない。TAAU
    // はいつも使える。
    [[nodiscard]] bool IsUpscalerAvailable(UpscalerKind kind, const UpscalerEnvironment& environment) noexcept;

    // 優先順位の並びを先頭から見て、使える最初の方式を返す。どれも使えなければ TAAU。
    [[nodiscard]] UpscalerKind SelectUpscaler(std::span<const UpscalerKind> priority,
                                              const UpscalerEnvironment& environment) noexcept;
}
