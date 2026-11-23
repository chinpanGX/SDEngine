#include <array>

#include <doctest/doctest.h>

#include "RenderPipeline/Passes/DeferredPassData.h"
#include "RenderPipeline/Passes/TransparentPass.h"
#include "RenderPipeline/Toon/ToonAlpha.h"

// FR-TOON-03 受け入れ条件: アルファモードで、パス、Depth Prepass、ブレンド、深度書き込みが決まる。
namespace
{
    using SDEngine::Asset::AlphaMode;
    using SDEngine::RenderPipeline::ResolveToonAlphaState;
    using SDEngine::RenderPipeline::ToonPass;
}

TEST_CASE("ToonAlpha: alpha mode decides the pass, depth prepass, blending and depth write")
{
    const auto opaque = ResolveToonAlphaState({.alpha_mode = AlphaMode::Opaque});
    CHECK(opaque.pass == ToonPass::ToonForward);
    CHECK(opaque.in_depth_prepass);
    CHECK_FALSE(opaque.blend);
    CHECK_FALSE(opaque.alpha_test);

    const auto mask = ResolveToonAlphaState({.alpha_mode = AlphaMode::Mask, .alpha_cutoff = 0.5f});
    CHECK(mask.pass == ToonPass::ToonForward);
    CHECK(mask.in_depth_prepass);
    CHECK_FALSE(mask.blend);
    CHECK(mask.alpha_test);

    for (const bool z_write : {false, true})
    {
        const auto blend = ResolveToonAlphaState({.alpha_mode = AlphaMode::Blend, .transparent_with_z_write = z_write});
        CHECK(blend.pass == ToonPass::Transparent);
        CHECK_FALSE(blend.in_depth_prepass);
        CHECK(blend.blend);
        CHECK_FALSE(blend.alpha_test);
        CHECK(blend.depth_write == z_write);
    }
}

TEST_CASE("ToonAlpha: renderQueueOffsetNumber orders transparents before distance")
{
    using SDEngine::RenderPipeline::TransparentDrawItem;
    // 遠い（距離 9）がオフセット 1 の物体は、近い（距離 1）がオフセット 0 の物体のあとに描かれる。
    std::array<TransparentDrawItem, 3> items = {};
    items[0].sort_distance = 9.0f;
    items[0].queue_offset = 1;
    items[0].order = 0;
    items[1].sort_distance = 1.0f;
    items[1].queue_offset = 0;
    items[1].order = 1;
    items[2].sort_distance = 5.0f;
    items[2].queue_offset = 0;
    items[2].order = 2;
    SDEngine::RenderPipeline::SortTransparentBackToFront(items);
    CHECK(items[0].order == 2); // オフセット 0、距離 5
    CHECK(items[1].order == 1); // オフセット 0、距離 1
    CHECK(items[2].order == 0); // オフセット 1
}
