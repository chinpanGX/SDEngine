#include <doctest/doctest.h>

#include "RenderPipeline/PostProcess/LookupTextures.h"

using SDEngine::RenderPipeline::IsValidLookupTexture;
using SDEngine::RenderPipeline::LookupTextureInfo;

TEST_CASE("lookup texture validation")
{
    CHECK(IsValidLookupTexture({false, 1024, 32, 1}));
    CHECK(IsValidLookupTexture({false, 256, 16, 1}));
    CHECK_FALSE(IsValidLookupTexture({true, 1024, 32, 1}));  // sRGB
    CHECK_FALSE(IsValidLookupTexture({false, 1024, 32, 6})); // mip あり
    CHECK_FALSE(IsValidLookupTexture({false, 512, 32, 1}));  // 幅が高さの 2 乗でない
    CHECK_FALSE(IsValidLookupTexture({false, 0, 0, 1}));
    CHECK_FALSE(IsValidLookupTexture({false, 1, 1, 1}));
}
