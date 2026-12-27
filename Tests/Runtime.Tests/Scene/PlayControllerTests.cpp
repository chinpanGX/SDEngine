#include <doctest/doctest.h>

#include "Scene/PlayController.h"

using SDEngine::Scene::PlayController;
using SDEngine::Scene::PlayState;

TEST_CASE("a step while paused runs exactly one frame and returns to paused")
{
    PlayController controller;
    controller.SetState(PlayState::Playing);
    controller.SetState(PlayState::Paused);
    CHECK_FALSE(controller.BeginFrame().run_play_only);

    controller.RequestStep();
    const auto step = controller.BeginFrame(); // コマ送りの 1 フレーム
    CHECK(step.run_play_only);
    CHECK(step.is_step);
    const auto after = controller.BeginFrame();
    CHECK_FALSE(after.run_play_only);
    CHECK_FALSE(after.is_step);
    CHECK(controller.GetState() == PlayState::Paused);
}

TEST_CASE("a step request is ignored unless paused")
{
    PlayController controller;
    controller.RequestStep(); // Stopped
    CHECK_FALSE(controller.BeginFrame().is_step);

    controller.SetState(PlayState::Playing);
    controller.RequestStep();
    const auto playing = controller.BeginFrame();
    CHECK(playing.run_play_only);
    CHECK_FALSE(playing.is_step);

    // Playing のときに出した要求は、Paused にしても残らない。
    controller.SetState(PlayState::Paused);
    CHECK_FALSE(controller.BeginFrame().run_play_only);
    CHECK(controller.GetState() == PlayState::Paused);
}

TEST_CASE("several step requests before a frame advance only one frame")
{
    PlayController controller;
    controller.SetState(PlayState::Paused);
    controller.RequestStep();
    controller.RequestStep();
    CHECK(controller.BeginFrame().is_step);
    CHECK_FALSE(controller.BeginFrame().is_step);
}

TEST_CASE("playing runs play-only systems every frame and stopped does not")
{
    PlayController controller;
    CHECK(controller.GetState() == PlayState::Stopped);
    CHECK_FALSE(controller.BeginFrame().run_play_only);

    controller.SetState(PlayState::Playing);
    for (int frame = 0; frame < 3; ++frame)
    {
        const auto advance = controller.BeginFrame();
        CHECK(advance.run_play_only);
        CHECK_FALSE(advance.is_step);
    }

    controller.SetState(PlayState::Stopped);
    CHECK_FALSE(controller.BeginFrame().run_play_only);
}

TEST_CASE("leaving paused drops a step that was not run yet")
{
    PlayController controller;
    controller.SetState(PlayState::Paused);
    controller.RequestStep();
    controller.SetState(PlayState::Stopped);
    controller.SetState(PlayState::Paused);
    CHECK_FALSE(controller.BeginFrame().run_play_only);
}

TEST_CASE("play controller: restart is reported once")
{
    PlayController controller;
    CHECK(controller.BeginFrame().restarts_play); // 初めの状態は、再生の前
    CHECK_FALSE(controller.BeginFrame().restarts_play);

    controller.SetState(PlayState::Playing);
    CHECK_FALSE(controller.BeginFrame().restarts_play);

    controller.SetState(PlayState::Paused);
    CHECK_FALSE(controller.BeginFrame().restarts_play);
    controller.SetState(PlayState::Playing);
    CHECK_FALSE(controller.BeginFrame().restarts_play); // 再開は、再生の始まりではない

    // 停止と再生が同じフレームに届いても、次の再生の最初のフレームで知らせる。
    controller.SetState(PlayState::Stopped);
    controller.SetState(PlayState::Playing);
    CHECK(controller.BeginFrame().restarts_play);
}
