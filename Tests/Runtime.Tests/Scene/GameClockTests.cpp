#include <doctest/doctest.h>

#include "Scene/GameClock.h"

TEST_CASE("the time scale multiplies the whole delta passed to systems")
{
    SDEngine::Scene::GameClock clock;
    CHECK(clock.GetTimeScale() == 1.0f);
    CHECK(clock.Advance(0.5f).delta_seconds == 0.5f); // 既定は 1
    clock.SetTimeScale(2.0f);
    CHECK(clock.Advance(0.5f).delta_seconds == 1.0f);
    clock.SetTimeScale(0.0f);
    CHECK(clock.Advance(0.5f).delta_seconds == 0.0f);
}

TEST_CASE("the frame index advances by one on every Advance, whatever the time scale is")
{
    SDEngine::Scene::GameClock clock;
    clock.SetTimeScale(0.0f);
    CHECK(clock.Advance(0.1f).frame_index == 0);
    CHECK(clock.Advance(0.1f).frame_index == 1);
    clock.SetTimeScale(3.0f);
    CHECK(clock.Advance(0.1f).frame_index == 2);
}

TEST_CASE("game clock: unscaled delta ignores the time scale")
{
    SDEngine::Scene::GameClock clock;
    clock.SetTimeScale(0.5f);
    const SDEngine::Scene::FrameTime time = clock.Advance(0.1f);
    CHECK(time.delta_seconds == 0.05f);
    CHECK(time.unscaled_delta_seconds == 0.1f);
}
