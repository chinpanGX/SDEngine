#include <array>
#include <chrono>
#include <functional>
#include <memory>
#include <thread>

#include <doctest/doctest.h>

#include "Core/TaskScheduler.h"
#include "Scene/PlayController.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"
#include "Scene/SystemTestHelpers.h"

using SDEngine::FrameTiming;
using SDEngine::Scene::PlayController;
using SDEngine::Scene::PlayState;
using SDEngine::Scene::SystemRunMode;
using SDEngine::Tests::MakeDesc;

namespace
{
    struct Counter
    {
        int count = 0;
        float last_delta_seconds = -1.0f;
    };

    class CountingSystem final : public SDEngine::Scene::ISystem
    {
      public:
        explicit CountingSystem(std::shared_ptr<Counter> counter) : counter(std::move(counter))
        {
        }

        void Update(SDEngine::Scene::SystemContext& context) override
        {
            ++this->counter->count;
            this->counter->last_delta_seconds = context.time.delta_seconds;
        }

      private:
        std::shared_ptr<Counter> counter;
    };

    std::function<std::unique_ptr<SDEngine::Scene::ISystem>()> Counting(const std::shared_ptr<Counter>& counter)
    {
        return [counter]() { return std::make_unique<CountingSystem>(counter); };
    }
}

// 受け入れ条件 1（FR-TIME-01。システムを通して）
TEST_CASE("a play-only system runs once per step and not while paused")
{
    SDEngine::TaskScheduler scheduler;
    const auto play_only = std::make_shared<Counter>();
    const auto always = std::make_shared<Counter>();
    const std::array<SDEngine::Scene::SystemDesc, 2> table = {{
        MakeDesc("PlayOnly", FrameTiming::Simulation, Counting(play_only), {}),
        MakeDesc("Always", FrameTiming::Simulation, Counting(always), {.run_mode = SystemRunMode::Always}),
    }};
    const auto schedule = SDEngine::Scene::BuildSchedule(table);
    REQUIRE(schedule.has_value());
    SDEngine::Scene::SystemRunner runner(*schedule);
    SDEngine::Scene::Scene scene;
    PlayController controller;
    controller.SetState(PlayState::Paused);

    const auto run_frame = [&] {
        scheduler.BeginFrame();
        runner.Run(scene, controller.BeginFrame());
    };

    for (int frame = 0; frame < 5; ++frame)
    {
        run_frame();
    }
    CHECK(play_only->count == 0);
    CHECK(always->count == 5);

    controller.RequestStep();
    run_frame();
    CHECK(play_only->count == 1);
    CHECK(always->count == 6);
    // コマ送りの 1 フレームは、実際の経過時間ではなく固定の 1/60 秒を渡す。
    CHECK(play_only->last_delta_seconds == SDEngine::Scene::STEP_DELTA_SECONDS);

    for (int frame = 0; frame < 5; ++frame)
    {
        run_frame();
    }
    CHECK(play_only->count == 1);
    CHECK(always->count == 11);
}

TEST_CASE("a step uses the fixed delta even after a long pause")
{
    SDEngine::TaskScheduler scheduler;
    const auto play_only = std::make_shared<Counter>();
    const std::array<SDEngine::Scene::SystemDesc, 1> table = {{
        MakeDesc("PlayOnly", FrameTiming::Simulation, Counting(play_only), {}),
    }};
    const auto schedule = SDEngine::Scene::BuildSchedule(table);
    REQUIRE(schedule.has_value());
    SDEngine::Scene::SystemRunner runner(*schedule);
    SDEngine::Scene::Scene scene;

    scheduler.BeginFrame();
    runner.Run(scene, SDEngine::Scene::FrameAdvance{.run_play_only = true, .is_step = false});
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    scheduler.BeginFrame();
    runner.Run(scene, SDEngine::Scene::FrameAdvance{.run_play_only = true, .is_step = true});
    CHECK(play_only->last_delta_seconds == SDEngine::Scene::STEP_DELTA_SECONDS);
}

TEST_CASE("the time scale multiplies the delta of a step frame and of a normal frame")
{
    SDEngine::TaskScheduler scheduler;
    const auto play_only = std::make_shared<Counter>();
    const std::array<SDEngine::Scene::SystemDesc, 1> table = {{
        MakeDesc("PlayOnly", FrameTiming::Simulation, Counting(play_only), {}),
    }};
    const auto schedule = SDEngine::Scene::BuildSchedule(table);
    REQUIRE(schedule.has_value());
    SDEngine::Scene::SystemRunner runner(*schedule);
    SDEngine::Scene::Scene scene;
    runner.GetGameClock().SetTimeScale(2.0f);

    scheduler.BeginFrame();
    runner.Run(scene, SDEngine::Scene::FrameAdvance{.run_play_only = true, .is_step = false}, 0.25f);
    CHECK(play_only->last_delta_seconds == 0.5f);
    scheduler.BeginFrame();
    runner.Run(scene, SDEngine::Scene::FrameAdvance{.run_play_only = true, .is_step = true}, 0.25f);
    CHECK(play_only->last_delta_seconds == SDEngine::Scene::STEP_DELTA_SECONDS * 2.0f);
    runner.GetGameClock().SetTimeScale(0.0f);
    scheduler.BeginFrame();
    runner.Run(scene, SDEngine::Scene::FrameAdvance{.run_play_only = true, .is_step = true}, 0.25f);
    CHECK(play_only->last_delta_seconds == 0.0f);
}
