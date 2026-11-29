#include <array>

#include <doctest/doctest.h>

#include "RenderPipeline/Upscale/UpscalerSelector.h"

// 環境ごとの選択の表。GPU を使わない。
TEST_CASE("the first available upscaler in the priority list is chosen for each environment")
{
    using namespace SDEngine::RenderPipeline;
    constexpr std::array priority{UpscalerKind::Dlss, UpscalerKind::Fsr, UpscalerKind::Xess,
                                  UpscalerKind::TemporalAntiAliasingUpscale};
    struct Row
    {
        UpscalerEnvironment environment;
        UpscalerKind expected;
    };
    const std::array rows{
        Row{{.gpu_vendor = GpuVendor::Nvidia, .has_dlss_sdk = true, .has_fsr_sdk = true, .has_xess_sdk = true},
            UpscalerKind::Dlss},
        Row{{.gpu_vendor = GpuVendor::Amd, .has_dlss_sdk = true, .has_fsr_sdk = true, .has_xess_sdk = true},
            UpscalerKind::Fsr},
        Row{{.gpu_vendor = GpuVendor::Nvidia, .has_dlss_sdk = false, .has_fsr_sdk = false, .has_xess_sdk = true},
            UpscalerKind::Xess},
        Row{{.gpu_vendor = GpuVendor::Other, .has_dlss_sdk = false, .has_fsr_sdk = false, .has_xess_sdk = false},
            UpscalerKind::TemporalAntiAliasingUpscale},
    };
    for (const Row& row : rows)
    {
        CHECK(SelectUpscaler(priority, row.environment) == row.expected);
    }
}

TEST_CASE("an empty priority list still falls back to the built-in TAAU")
{
    using namespace SDEngine::RenderPipeline;
    CHECK(SelectUpscaler({}, UpscalerEnvironment{}) == UpscalerKind::TemporalAntiAliasingUpscale);
}
