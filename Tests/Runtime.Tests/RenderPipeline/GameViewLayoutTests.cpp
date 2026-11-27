#include <doctest/doctest.h>

#include "RenderPipeline/GameViewLayout.h"

using namespace SDEngine::RenderPipeline;

TEST_CASE("GameViewLayout: 16:9 を 800x600 のパネルに収める")
{
    const auto l = ComputeGameViewLayout(800, 600, GameViewAspect::R16x9, GameViewResolution::Panel);
    CHECK(l.render_width == 800);
    CHECK(l.render_height == 450);
    CHECK(l.viewport_x == 0);
    CHECK(l.viewport_y == 75);
}

TEST_CASE("GameViewLayout: Free Aspect と Panel はパネル全体")
{
    const auto l = ComputeGameViewLayout(800, 600, GameViewAspect::Free, GameViewResolution::Panel);
    CHECK(l.render_width == 800);
    CHECK(l.render_height == 600);
    CHECK(l.viewport_x == 0);
    CHECK(l.viewport_y == 0);
}

TEST_CASE("GameViewLayout: 固定の Res は、その大きさで描き、表示はパネルに収める")
{
    const auto l = ComputeGameViewLayout(800, 600, GameViewAspect::Free, GameViewResolution::R1920x1080);
    CHECK(l.render_width == 1920);
    CHECK(l.render_height == 1080);
    CHECK(l.viewport_width == 800);
    CHECK(l.viewport_height == 450);
    CHECK(l.viewport_y == 75);
}

TEST_CASE("GameViewLayout: パネルが 0 なら 0")
{
    const auto l = ComputeGameViewLayout(0, 600, GameViewAspect::R4x3, GameViewResolution::Panel);
    CHECK(l.render_width == 0);
}

TEST_CASE("GameViewLayout: 固定の Res では Aspect を使わない")
{
    // 16:9、16:10、4:3 のどれを選んでも、描く大きさと出す範囲は Free と同じ。
    for (const auto aspect :
         {GameViewAspect::Free, GameViewAspect::R16x9, GameViewAspect::R16x10, GameViewAspect::R4x3})
    {
        const auto l = ComputeGameViewLayout(800, 600, aspect, GameViewResolution::R1280x720);
        CHECK(l.render_width == 1280);
        CHECK(l.render_height == 720);
        CHECK(l.viewport_width == 800);
        CHECK(l.viewport_height == 450);
        CHECK(l.viewport_x == 0);
        CHECK(l.viewport_y == 75);
    }
}

TEST_CASE("GameViewLayout: 固定の Res がパネルに収まるときは、等倍で中央に出す")
{
    const auto l = ComputeGameViewLayout(2000, 1200, GameViewAspect::R16x9, GameViewResolution::R1280x720);
    CHECK(l.render_width == 1280);
    CHECK(l.render_height == 720);
    CHECK(l.viewport_width == 1280);
    CHECK(l.viewport_height == 720);
    CHECK(l.viewport_x == 360);
    CHECK(l.viewport_y == 240);
}

TEST_CASE("GameViewLayout: Aspect と Res の組ごとの、出す範囲の大きさ")
{
    struct Case
    {
        uint32_t panel_width;
        uint32_t panel_height;
        GameViewAspect aspect;
        GameViewResolution resolution;
        uint32_t width;
        uint32_t height;
    };
    const Case cases[] = {
        {800, 600, GameViewAspect::Free, GameViewResolution::Panel, 800, 600},
        {800, 600, GameViewAspect::R16x9, GameViewResolution::Panel, 800, 450},
        {800, 600, GameViewAspect::R16x10, GameViewResolution::Panel, 800, 500},
        {1000, 600, GameViewAspect::R4x3, GameViewResolution::Panel, 800, 600},
        {2560, 1440, GameViewAspect::Free, GameViewResolution::R1920x1080, 1920, 1080}, // 収まるときは等倍
        {2560, 1440, GameViewAspect::R4x3, GameViewResolution::R1280x720, 1280, 720},   // Res 固定なら Aspect は無効
        {960, 1000, GameViewAspect::Free, GameViewResolution::R1920x1080, 960, 540},
        {0, 600, GameViewAspect::R16x9, GameViewResolution::Panel, 0, 0},
    };
    for (const auto& c : cases)
    {
        const auto l = ComputeGameViewLayout(c.panel_width, c.panel_height, c.aspect, c.resolution);
        CAPTURE(c.panel_width);
        CAPTURE(c.panel_height);
        CHECK(l.viewport_width == c.width);
        CHECK(l.viewport_height == c.height);
        // 余白は左右、上下で同じ（中央に置く）。パネルが 0 のときは、全部 0。
        CHECK(l.viewport_x == (c.width == 0 ? 0 : (c.panel_width - c.width) / 2));
        CHECK(l.viewport_y == (c.height == 0 ? 0 : (c.panel_height - c.height) / 2));
    }
}
