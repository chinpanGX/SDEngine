#include <limits>

#include <doctest/doctest.h>

#include "EditorLink/EditorSession.h"
#include "EditorLink/Protocol/Messages.h"
#include "Scene/GameClock.h"
#include "Scene/PlayController.h"

using SDEngine::EditorLink::ApplySetPlayState;
using SDEngine::EditorLink::SetPlayState;
using SDEngine::Scene::PlayController;
using SDEngine::Scene::PlayState;

TEST_CASE("SetPlayState changes the state of the PlayController")
{
    PlayController controller;
    CHECK(ApplySetPlayState(controller, SetPlayState{.state = "playing"}));
    CHECK(controller.GetState() == PlayState::Playing);
    CHECK(ApplySetPlayState(controller, SetPlayState{.state = "paused"}));
    CHECK(controller.GetState() == PlayState::Paused);
    CHECK(ApplySetPlayState(controller, SetPlayState{.state = "stopped"}));
    CHECK(controller.GetState() == PlayState::Stopped);
}

TEST_CASE("SetPlayState with stepFrame advances one frame only while paused")
{
    PlayController controller;
    CHECK(ApplySetPlayState(controller, SetPlayState{.state = "paused", .step_frame = true}));
    CHECK(controller.BeginFrame().is_step);
    CHECK_FALSE(controller.BeginFrame().run_play_only);

    // Paused 以外では、stepFrame を受けない。
    CHECK(ApplySetPlayState(controller, SetPlayState{.state = "playing", .step_frame = true}));
    CHECK_FALSE(controller.BeginFrame().is_step);
    CHECK(controller.GetState() == PlayState::Playing);
}

TEST_CASE("a step request that is not run yet survives another paused message")
{
    PlayController controller;
    CHECK(ApplySetPlayState(controller, SetPlayState{.state = "paused", .step_frame = true}));
    CHECK(ApplySetPlayState(controller, SetPlayState{.state = "paused"}));
    CHECK(controller.BeginFrame().is_step);
}

TEST_CASE("SetPlayState with an unknown state is rejected and changes nothing")
{
    PlayController controller;
    controller.SetState(PlayState::Playing);
    CHECK_FALSE(ApplySetPlayState(controller, SetPlayState{.state = "rewind"}));
    CHECK(controller.GetState() == PlayState::Playing);
}

TEST_CASE("the message strings of the play states are the ones the editor sends")
{
    CHECK(SDEngine::EditorLink::ToMessageString(PlayState::Stopped) == "stopped");
    CHECK(SDEngine::EditorLink::ToMessageString(PlayState::Playing) == "playing");
    CHECK(SDEngine::EditorLink::ToMessageString(PlayState::Paused) == "paused");
}

TEST_CASE("SetTimeScale sets the time scale of the GameClock as it is, and ignores values that are not finite")
{
    SDEngine::Scene::GameClock clock;
    CHECK(SDEngine::EditorLink::ApplySetTimeScale(clock, SDEngine::EditorLink::SetTimeScale{.time_scale = 2.5f}));
    CHECK(clock.GetTimeScale() == 2.5f);
    // 範囲の丸めはエディタが行う。ランタイムは受け取った値をそのまま使う。
    CHECK(SDEngine::EditorLink::ApplySetTimeScale(clock, SDEngine::EditorLink::SetTimeScale{.time_scale = 0.0f}));
    CHECK(clock.GetTimeScale() == 0.0f);
    CHECK_FALSE(SDEngine::EditorLink::ApplySetTimeScale(
        clock, SDEngine::EditorLink::SetTimeScale{.time_scale = std::numeric_limits<float>::quiet_NaN()}));
    CHECK(clock.GetTimeScale() == 0.0f);
}
