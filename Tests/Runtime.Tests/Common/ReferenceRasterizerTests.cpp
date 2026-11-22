#include <doctest/doctest.h>

#include "Common/ReferenceRasterizer.h"

TEST_CASE("the reference rasterizer covers exactly half of a square split along the diagonal by the top-left rule")
{
    // 4×4 の正方形を対角線で 2 つに分けると、対角線の上の画素の中心は、片方の三角形だけに入る。
    using SDEngine::Tests::CountCoveredPixels;
    using SDEngine::Tests::IsCovered;
    const uint32_t upper = CountCoveredPixels({0, 0}, {4, 0}, {4, 4}, 4, 4);
    const uint32_t lower = CountCoveredPixels({0, 0}, {4, 4}, {0, 4}, 4, 4);
    CHECK(upper + lower == 16);
    // 対角線は右上の三角形の左辺なので、top-left 規則で対角線の上の 4 画素は右上の三角形に入る。
    CHECK(upper == 10);
    CHECK(lower == 6);
    for (uint32_t i = 0; i < 4; ++i)
    {
        CHECK(IsCovered({0, 0}, {4, 0}, {4, 4}, i, i));
        CHECK_FALSE(IsCovered({0, 0}, {4, 4}, {0, 4}, i, i));
    }
}
