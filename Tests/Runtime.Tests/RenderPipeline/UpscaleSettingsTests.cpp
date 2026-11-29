#include <doctest/doctest.h>

#include "RenderPipeline/Upscale/UpscaleSettings.h"

// 内部解像度の丸め。GPU を使わない。
TEST_CASE("internal resolution rounds to even sizes and render scale 1 disables upscaling")
{
    using namespace SDEngine::RenderPipeline;
    CHECK(ComputeInternalResolution({1920, 1080}, 0.6666667f) == Uint2{1280, 720});
    CHECK(ComputeInternalResolution({1920, 1080}, 0.3f) == Uint2{960, 540}); // 最小 0.5 に切る
    CHECK_FALSE(IsUpscaling(1.0f));
}
