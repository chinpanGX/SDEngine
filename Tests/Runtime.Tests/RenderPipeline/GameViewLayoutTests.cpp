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
