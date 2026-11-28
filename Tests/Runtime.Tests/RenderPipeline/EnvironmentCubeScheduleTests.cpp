#include <doctest/doctest.h>

#include "RenderPipeline/AtmosphereParameters.h"
#include "RenderPipeline/EnvironmentCubeSchedule.h"
#include "RenderPipeline/SunState.h"

using namespace SDEngine;
using namespace SDEngine::RenderPipeline;

// 受け入れ条件（FR-TOD-03 の面の更新。D-TOD-03）
TEST_CASE("environment cube face schedule updates one face per frame and swaps after six")
{
    EnvironmentCubeSchedule schedule({.faces_per_frame = 1});
    for (uint32_t frame = 0; frame < 6; ++frame)
    {
        const auto step = schedule.Advance(true);
        REQUIRE(step.faces.size() == 1);
        CHECK(step.faces[0] == frame);
        CHECK(step.swap == (frame == 5));
    }
    // 太陽が止まったら、7 フレーム目は何もしない。
    const auto idle = schedule.Advance(false);
    CHECK(idle.faces.empty());
    CHECK_FALSE(idle.swap);
}

TEST_CASE("environment cube face schedule clamps faces per frame and splits evenly")
{
    EnvironmentCubeSchedule schedule({.faces_per_frame = 4});
    const auto first = schedule.Advance(true);
    CHECK(first.faces.size() == 4);
    CHECK_FALSE(first.swap);
    const auto second = schedule.Advance(true);
    CHECK(second.faces.size() == 2);
    CHECK(second.swap);
    EnvironmentCubeSchedule zero({.faces_per_frame = 0});
    CHECK(zero.Advance(true).faces.size() == 1);
}

TEST_CASE("environment cube face schedule builds all faces at once when forced or after idle")
{
    EnvironmentCubeSchedule schedule({.faces_per_frame = 1});
    const auto forced = schedule.Advance(false, true);
    CHECK(forced.faces.size() == 6);
    CHECK(forced.swap);
    // 止まっている間（idle）に太陽が動いたら、1 回で全部作る。
    CHECK(schedule.Advance(false).faces.empty());
    const auto jump = schedule.Advance(true);
    CHECK(jump.faces.size() == 6);
    CHECK(jump.swap);
}

// 受け入れ条件（FR-TOD-03 の動いた判定。決めたこと 6）
TEST_CASE("sun state reports moved only beyond the angle and intensity thresholds")
{
    SunState state;
    const Float3 up{0, 1, 0};
    const Float3 white{1, 1, 1};
    CHECK(state.Update(up, white, false)); // 最初は動いた扱い
    CHECK_FALSE(state.Update(up, white, false));
    CHECK_FALSE(state.Update(Float3{0.0001f, 1.0f, 0}, white, false)); // 約 0.006 度
    CHECK(state.Update(Float3{0.01f, 1.0f, 0}, white, false));         // 約 0.57 度
    CHECK(state.Update(Float3{0.01f, 1.0f, 0}, Float3{1.1f, 1.1f, 1.1f}, false));
    CHECK(state.Update(Float3{0.01f, 1.0f, 0}, Float3{1.1f, 1.1f, 1.1f}, true));
}

// エディタにつないだランタイム: 空のワールドを描いた次のフレームにシーンの太陽が入る（idle になる前）。
// 面を分けると、古い環境光のまま 6 フレーム描くので、切り替わりは全面を 1 フレームで作る。
TEST_CASE("environment cube is rebuilt in one frame when the sun appears right after the first frame")
{
    SunState state;
    EnvironmentCubeSchedule schedule({.faces_per_frame = 1});
    const Float3 up{0, 1, 0};
    const Float3 sun{0.3f, 0.8f, 0.5f};
    const Float3 white{1, 1, 1};

    // 1 フレーム目: 太陽が無い。最初の 1 回は全面。
    bool moved = state.Update(up, Float3{0, 0, 0}, false, false);
    CHECK(state.IsJump());
    CHECK(schedule.Advance(moved, state.IsJump()).swap);

    // 2 フレーム目: 太陽が入った。止まっていなくても、全面を作って入れ替える。
    moved = state.Update(sun, white, false, true);
    CHECK(moved);
    CHECK(state.IsJump());
    const auto appeared = schedule.Advance(moved, state.IsJump());
    CHECK(appeared.faces.size() == 6);
    CHECK(appeared.swap);

    // 続けて動くときは切り替わりではなく、1 面ずつに分ける。途中で太陽が消えたら、また全面。
    moved = state.Update(Float3{0.4f, 0.8f, 0.5f}, white, false, true);
    CHECK(moved);
    CHECK_FALSE(state.IsJump());
    const auto split = schedule.Advance(moved, state.IsJump());
    CHECK(split.faces.size() == 1);
    CHECK_FALSE(split.swap);
    moved = state.Update(up, Float3{0, 0, 0}, false, false);
    const auto removed = schedule.Advance(moved, state.IsJump());
    CHECK(removed.faces.size() == 6);
    CHECK(removed.swap);

    // 動かないフレームは切り替わりではない。一様な環境の有無の変化は切り替わり。
    CHECK_FALSE(state.Update(up, Float3{0, 0, 0}, false, false));
    CHECK_FALSE(state.IsJump());
    CHECK(state.Update(up, white, true, false));
    CHECK(state.IsJump());
}

TEST_CASE("sun state accumulates slow drift against the last accepted sun")
{
    SunState state;
    CHECK(state.Update(Float3{0, 1, 0}, Float3{1, 1, 1}, false));
    bool moved = false;
    for (int i = 1; i <= 200 && !moved; ++i)
    {
        moved = state.Update(Float3{0.00005f * static_cast<float>(i), 1.0f, 0}, Float3{1, 1, 1}, false);
    }
    CHECK(moved);
}

// 受け入れ条件（FR-TOD-03 の太陽の透過率。決めたこと 5）
TEST_CASE("sun transmittance is below one at noon, redder at sunset and zero below the horizon")
{
    const PhysicallyBasedSky sky;
    const Float3 noon = ComputeSunTransmittance(MakeAtmosphereParameters(sky, {0, 1, 0}, {1, 1, 1}));
    CHECK(noon.x > 0.5f);
    CHECK(noon.x < 1.0f);
    const Float3 sunset = ComputeSunTransmittance(MakeAtmosphereParameters(sky, {1, 0.02f, 0}, {1, 1, 1}));
    CHECK(sunset.x > sunset.z);
    CHECK(sunset.x < noon.x);
    const Float3 below = ComputeSunTransmittance(MakeAtmosphereParameters(sky, {0, -1, 0}, {1, 1, 1}));
    CHECK(below.x == 0.0f);
    CHECK(below.y == 0.0f);
    CHECK(below.z == 0.0f);
}
