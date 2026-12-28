#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <initializer_list>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Common/AllocationCounter.h"
#include "Core/Async.h"
#include "Core/FrameTiming.h"
#include "Core/OperationCanceledException.h"
#include "Core/TaskScheduler.h"
#include "Core/TaskVoid.h"
#include "Scene/FixedStepClock.h"
#include "Scene/PlayController.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/SystemRunner.h"
#include "Scene/SystemSchedule.h"
#include "Scene/SystemTestHelpers.h"

using SDEngine::FrameTiming;
using SDEngine::Scene::FixedStepClock;
using SDEngine::Scene::FrameAdvance;
using SDEngine::Scene::PlayController;
using SDEngine::Scene::PlayState;
using SDEngine::Scene::SystemContext;
using SDEngine::Scene::SystemRunMode;

namespace
{
    using Labels = std::vector<std::string>;

    constexpr FrameAdvance PLAYING = {.run_play_only = true};

    // システムとコルーチンが動いた順と、システムが受け取った値。
    struct Trace
    {
        Labels labels;
        std::vector<float> fixed_deltas;
        std::vector<float> simulation_deltas;
        std::vector<const FixedStepClock*> clocks;
        float alpha_in_simulation = -1.0f;
        float accumulated_in_simulation = -1.0f;
        uint32_t update_count = 0;
        // 偽の間は、回数だけを数える（並びに足すと確保するので、確保を数えるテストが使う）。
        bool is_recording = true;
        // システムの Update の終わりに呼ぶ。テストが、段階の中から待ちを登録したり設定を変えたりする。
        std::function<void(FrameTiming, SystemContext&)> hook;
    };

    class TracingSystem final : public SDEngine::Scene::ISystem
    {
      public:
        TracingSystem(std::shared_ptr<Trace> trace, FrameTiming timing) : trace(std::move(trace)), timing(timing)
        {
        }

        void Update(SystemContext& context) override
        {
            ++this->trace->update_count;
            if (!this->trace->is_recording)
            {
                return;
            }
            this->trace->labels.emplace_back(
                SDEngine::FRAME_TIMING_NAMES[static_cast<uint32_t>(this->timing)].substr(0, 1));
            this->trace->clocks.push_back(context.fixed_clock);
            if (this->timing == FrameTiming::FixedUpdate)
            {
                this->trace->fixed_deltas.push_back(context.time.delta_seconds);
            }
            if (this->timing == FrameTiming::Simulation)
            {
                this->trace->simulation_deltas.push_back(context.time.delta_seconds);
                if (context.fixed_clock != nullptr)
                {
                    this->trace->alpha_in_simulation = context.fixed_clock->GetAlpha();
                    this->trace->accumulated_in_simulation = context.fixed_clock->GetAccumulatedSeconds();
                }
            }
            if (this->trace->hook)
            {
                this->trace->hook(this->timing, context);
            }
        }

      private:
        std::shared_ptr<Trace> trace;
        FrameTiming timing;
    };

    // 段階ごとに 1 つのシステム（名前は段階の頭文字）を登録して、フレームを回す。
    struct Fixture
    {
        explicit Fixture(std::initializer_list<FrameTiming> timings = {FrameTiming::FixedUpdate},
                         SystemRunMode run_mode = SystemRunMode::PlayingOnly)
        {
            std::vector<SDEngine::Scene::SystemDesc> table;
            for (const FrameTiming timing : timings)
            {
                table.push_back(SDEngine::Tests::MakeDesc(
                    SDEngine::FRAME_TIMING_NAMES[static_cast<uint32_t>(timing)].substr(0, 1), timing,
                    [trace = this->trace, timing]() { return std::make_unique<TracingSystem>(trace, timing); },
                    {.run_mode = run_mode}));
            }
            const auto schedule = SDEngine::Scene::BuildSchedule(table);
            REQUIRE(schedule.has_value());
            this->runner.emplace(*schedule);
        }

        void RunFrame(float raw_delta_seconds, FrameAdvance advance = PLAYING)
        {
            this->scheduler.BeginFrame();
            this->runner->Run(this->scene, advance, raw_delta_seconds);
        }

        // このフレームで FixedUpdate が動いた回数。
        uint32_t RunFrameAndCountSteps(float raw_delta_seconds, FrameAdvance advance = PLAYING)
        {
            const size_t before = this->trace->fixed_deltas.size();
            this->RunFrame(raw_delta_seconds, advance);
            return static_cast<uint32_t>(this->trace->fixed_deltas.size() - before);
        }

        SDEngine::TaskScheduler scheduler;
        std::shared_ptr<Trace> trace = std::make_shared<Trace>();
        SDEngine::Scene::Scene scene;
        std::optional<SDEngine::Scene::SystemRunner> runner;
    };

    int32_t CountSteps(float raw_delta_seconds, uint32_t frame_count, float time_scale = 1.0f)
    {
        Fixture fixture;
        fixture.runner->GetGameClock().SetTimeScale(time_scale);
        for (uint32_t frame = 0; frame < frame_count; ++frame)
        {
            fixture.RunFrame(raw_delta_seconds);
        }
        for (const float delta : fixture.trace->fixed_deltas)
        {
            CHECK(delta == 0.02f);
        }
        return static_cast<int32_t>(fixture.trace->fixed_deltas.size());
    }

    bool IsNear(float value, float expected)
    {
        return std::abs(value - expected) < 0.00001f;
    }

    SDEngine::TaskVoid WaitThenRecord(std::shared_ptr<Trace> trace, uint32_t wait_count)
    {
        for (uint32_t index = 0; index < wait_count; ++index)
        {
            co_await SDEngine::Async::WaitForTiming(FrameTiming::FixedUpdate);
            trace->labels.emplace_back("task");
        }
    }

    SDEngine::TaskVoid WaitNextFrameThenRecord(std::shared_ptr<Trace> trace)
    {
        co_await SDEngine::Async::NextFrame(FrameTiming::FixedUpdate);
        trace->labels.emplace_back("task");
    }

    SDEngine::TaskVoid WaitTimingUntilCanceled(std::shared_ptr<Trace> trace, std::stop_token stop_token)
    {
        try
        {
            co_await SDEngine::Async::WaitForTiming(FrameTiming::FixedUpdate, stop_token);
            trace->labels.emplace_back("resumed");
        }
        catch (const SDEngine::OperationCanceledException&)
        {
            trace->labels.emplace_back("canceled wait");
        }
    }

    SDEngine::TaskVoid DelayFramesUntilCanceled(std::shared_ptr<Trace> trace, std::stop_token stop_token)
    {
        try
        {
            co_await SDEngine::Async::DelayFrame(100, FrameTiming::FixedUpdate, stop_token);
            trace->labels.emplace_back("resumed");
        }
        catch (const SDEngine::OperationCanceledException&)
        {
            trace->labels.emplace_back("canceled delay");
        }
    }
}

TEST_CASE("fixed update: sixty frames make fifty steps")
{
    Fixture fixture({FrameTiming::FixedUpdate, FrameTiming::Simulation});
    for (uint32_t frame = 0; frame < 60; ++frame)
    {
        fixture.RunFrame(1.0f / 60.0f);
    }
    const size_t step_count = fixture.trace->fixed_deltas.size();
    CHECK((step_count == 49 || step_count == 50));
    for (const float delta : fixture.trace->fixed_deltas)
    {
        CHECK(delta == 0.02f);
    }
    // ほかの段階に渡す経過時間は変えない。
    CHECK(fixture.trace->simulation_deltas.size() == 60);
    for (const float delta : fixture.trace->simulation_deltas)
    {
        CHECK(delta == 1.0f / 60.0f);
    }
}

TEST_CASE("fixed update: step count does not depend on the frame rate")
{
    const int32_t at_60 = CountSteps(1.0f / 60.0f, 600);
    const int32_t at_144 = CountSteps(1.0f / 144.0f, 1440);
    const int32_t at_30 = CountSteps(1.0f / 30.0f, 300);
    for (const int32_t count : {at_60, at_144, at_30})
    {
        CHECK(count >= 499);
        CHECK(count <= 501);
    }
    CHECK(std::abs(at_60 - at_144) <= 1);
    CHECK(std::abs(at_60 - at_30) <= 1);
    CHECK(std::abs(at_144 - at_30) <= 1);
}

TEST_CASE("fixed update: a long frame is capped")
{
    SUBCASE("one long frame")
    {
        Fixture fixture({FrameTiming::FixedUpdate, FrameTiming::Simulation});
        CHECK(fixture.RunFrameAndCountSteps(1.0f) == 16);
        CHECK(fixture.trace->simulation_deltas == std::vector<float>{1.0f});
    }
    SUBCASE("the remainder of the frame before is not capped")
    {
        Fixture fixture({FrameTiming::FixedUpdate, FrameTiming::Simulation});
        CHECK(fixture.RunFrameAndCountSteps(0.01f) == 0);
        CHECK(fixture.RunFrameAndCountSteps(1.0f) == 17); // 0.01 + 0.3333333 = 17.17 刻み
        CHECK(fixture.trace->simulation_deltas == std::vector<float>{0.01f, 1.0f});
    }
}

TEST_CASE("fixed update: time scale changes the step count")
{
    const int32_t full = CountSteps(1.0f / 60.0f, 600, 1.0f);
    const int32_t half = CountSteps(1.0f / 60.0f, 600, 0.5f);
    const int32_t none = CountSteps(1.0f / 60.0f, 600, 0.0f);
    CHECK(none == 0);
    CHECK(half >= 249);
    CHECK(half <= 251);
    CHECK(std::abs(half * 2 - full) <= 2);
}

TEST_CASE("fixed update: order is between initialization and simulation")
{
    Fixture fixture(
        {FrameTiming::Presentation, FrameTiming::Initialization, FrameTiming::Simulation, FrameTiming::FixedUpdate});
    fixture.RunFrame(0.04f);
    CHECK(fixture.trace->labels == Labels{"I", "F", "F", "S", "P"});

    const auto order = fixture.runner->GetExecutionOrder();
    CHECK(order[1] == Labels{"F"});
    CHECK(SDEngine::FRAME_TIMING_NAMES[0] == "Initialization");
    CHECK(SDEngine::FRAME_TIMING_NAMES[1] == "FixedUpdate");
    CHECK(SDEngine::FRAME_TIMING_NAMES[2] == "Simulation");
    CHECK(SDEngine::FRAME_TIMING_NAMES[3] == "Presentation");
}

TEST_CASE("fixed update: one wait advances one step")
{
    Fixture fixture;
    WaitThenRecord(fixture.trace, 3).Forget();

    fixture.RunFrame(0.04f);
    CHECK(fixture.trace->labels == Labels{"task", "F", "task", "F"});
    fixture.RunFrame(0.0f);
    CHECK(fixture.trace->labels.size() == 4); // 刻みの無いフレームでは再開しない
    fixture.RunFrame(0.02f);
    CHECK(fixture.trace->labels == Labels{"task", "F", "task", "F", "task", "F"});
}

TEST_CASE("fixed update: a wait from simulation resumes in the next step")
{
    Fixture fixture({FrameTiming::FixedUpdate, FrameTiming::Simulation});
    // hook は Trace の中にあるので、Trace を持つと循環する。弱い参照で持つ。
    fixture.trace->hook = [trace = std::weak_ptr(fixture.trace), started = false](FrameTiming timing,
                                                                                  SystemContext&) mutable {
        if (timing == FrameTiming::Simulation && !started)
        {
            started = true;
            WaitThenRecord(trace.lock(), 1).Forget();
        }
    };

    fixture.RunFrame(0.01f);
    CHECK(fixture.trace->labels == Labels{"S"});
    fixture.RunFrame(0.01f);
    CHECK(fixture.trace->labels == Labels{"S", "task", "F", "S"});
}

TEST_CASE("fixed update: next frame skips the second step")
{
    Fixture fixture;
    // hook は Trace の中にあるので、Trace を持つと循環する。弱い参照で持つ。
    fixture.trace->hook = [trace = std::weak_ptr(fixture.trace), started = false](FrameTiming, SystemContext&) mutable {
        if (!started)
        {
            started = true;
            WaitNextFrameThenRecord(trace.lock()).Forget();
        }
    };

    fixture.RunFrame(0.04f);
    CHECK(fixture.trace->labels == Labels{"F", "F"});
    fixture.RunFrame(0.02f);
    CHECK(fixture.trace->labels == Labels{"F", "F", "task", "F"});
}

TEST_CASE("fixed update: a wait survives pause and stop")
{
    Fixture fixture;
    PlayController controller;
    controller.SetState(PlayState::Playing);
    fixture.RunFrame(0.01f, controller.BeginFrame());
    WaitThenRecord(fixture.trace, 1).Forget();

    controller.SetState(PlayState::Paused);
    fixture.RunFrame(1.0f, controller.BeginFrame());
    fixture.RunFrame(1.0f, controller.BeginFrame());
    controller.SetState(PlayState::Stopped);
    fixture.RunFrame(1.0f, controller.BeginFrame());
    fixture.RunFrame(1.0f, controller.BeginFrame());
    controller.SetState(PlayState::Playing);
    fixture.RunFrame(0.01f, controller.BeginFrame());
    CHECK(fixture.trace->labels.empty());

    fixture.RunFrame(0.01f, controller.BeginFrame());
    CHECK(fixture.trace->labels == Labels{"task", "F"});
}

TEST_CASE("fixed update: a stop request is seen at the next step")
{
    Fixture fixture;
    PlayController controller;
    std::stop_source stop_source;
    WaitTimingUntilCanceled(fixture.trace, stop_source.get_token()).Forget();
    DelayFramesUntilCanceled(fixture.trace, stop_source.get_token()).Forget();
    stop_source.request_stop();

    for (uint32_t frame = 0; frame < 3; ++frame)
    {
        fixture.RunFrame(1.0f, controller.BeginFrame());
    }
    controller.SetState(PlayState::Playing);
    fixture.runner->GetGameClock().SetTimeScale(0.0f);
    fixture.RunFrame(0.02f, controller.BeginFrame());
    CHECK(fixture.trace->labels.empty()); // 刻みの無いフレームでは、キャンセルにも気づかない

    fixture.runner->GetGameClock().SetTimeScale(1.0f);
    fixture.RunFrame(0.02f, controller.BeginFrame());
    REQUIRE(fixture.trace->labels.size() == 3);
    CHECK(fixture.trace->labels[2] == "F");
    const Labels canceled(fixture.trace->labels.begin(), fixture.trace->labels.begin() + 2);
    const bool both_canceled =
        canceled == Labels{"canceled wait", "canceled delay"} || canceled == Labels{"canceled delay", "canceled wait"};
    CHECK(both_canceled);
}

TEST_CASE("fixed update: does not run when stopped or paused")
{
    Fixture fixture({FrameTiming::FixedUpdate}, SystemRunMode::Always);
    PlayController controller;
    for (uint32_t frame = 0; frame < 3; ++frame)
    {
        CHECK(fixture.RunFrameAndCountSteps(1.0f, controller.BeginFrame()) == 0);
    }
    controller.SetState(PlayState::Playing);
    CHECK(fixture.RunFrameAndCountSteps(0.015f, controller.BeginFrame()) == 0);
    controller.SetState(PlayState::Paused);
    for (uint32_t frame = 0; frame < 3; ++frame)
    {
        CHECK(fixture.RunFrameAndCountSteps(1.0f, controller.BeginFrame()) == 0);
    }
    controller.SetState(PlayState::Playing);
    // 一時停止では、ためた時間を残す（0.015 + 0.01 で 1 刻み）。
    CHECK(fixture.RunFrameAndCountSteps(0.01f, controller.BeginFrame()) == 1);
}

TEST_CASE("fixed update: a new play starts from zero")
{
    for (const uint32_t stopped_frame_count : {0u, 1u})
    {
        CAPTURE(stopped_frame_count);
        Fixture fixture;
        PlayController controller;
        controller.SetState(PlayState::Playing);
        CHECK(fixture.RunFrameAndCountSteps(0.015f, controller.BeginFrame()) == 0);
        controller.SetState(PlayState::Stopped);
        for (uint32_t frame = 0; frame < stopped_frame_count; ++frame)
        {
            fixture.RunFrame(1.0f, controller.BeginFrame());
        }
        controller.SetState(PlayState::Playing);
        CHECK(fixture.RunFrameAndCountSteps(0.01f, controller.BeginFrame()) == 0);
    }
}

TEST_CASE("fixed update: a frame step adds one sixtieth")
{
    Fixture fixture;
    PlayController controller;
    controller.SetState(PlayState::Playing);
    controller.SetState(PlayState::Paused);
    std::vector<uint32_t> counts;
    for (uint32_t frame = 0; frame < 6; ++frame)
    {
        controller.RequestStep();
        counts.push_back(fixture.RunFrameAndCountSteps(0.25f, controller.BeginFrame()));
    }
    CHECK(counts == std::vector<uint32_t>{0, 1, 1, 1, 1, 1});
}

TEST_CASE("fixed update: systems read the clock from the context")
{
    Fixture fixture(
        {FrameTiming::Initialization, FrameTiming::FixedUpdate, FrameTiming::Simulation, FrameTiming::Presentation});
    fixture.RunFrame(0.05f);
    REQUIRE(fixture.trace->clocks.size() == 5);
    for (const FixedStepClock* clock : fixture.trace->clocks)
    {
        CHECK(clock == &fixture.runner->GetFixedStepClock());
    }
    // Simulation の時点で、全部の刻みを引いたあとの値になる。
    CHECK(IsNear(fixture.trace->alpha_in_simulation, 0.5f));
    CHECK(IsNear(fixture.trace->accumulated_in_simulation, 0.01f));
}

TEST_CASE("fixed update: a step change takes effect in the next frame")
{
    Fixture fixture({FrameTiming::Initialization, FrameTiming::FixedUpdate});
    fixture.trace->hook = [runner = &*fixture.runner, changed = false](FrameTiming timing, SystemContext&) mutable {
        if (timing == FrameTiming::Initialization && !changed)
        {
            changed = true;
            runner->GetFixedStepClock().SetStepSeconds(0.01f);
        }
    };
    fixture.RunFrame(0.04f);
    fixture.RunFrame(0.02f);
    CHECK(fixture.trace->fixed_deltas == std::vector<float>{0.02f, 0.02f, 0.01f, 0.01f});
}

TEST_CASE("fixed update: steady frames do not allocate")
{
    Fixture fixture({FrameTiming::FixedUpdate, FrameTiming::Simulation});
    fixture.trace->is_recording = false;
    for (uint32_t frame = 0; frame < 3; ++frame)
    {
        fixture.RunFrame(1.0f / 30.0f);
    }
    const uint32_t updates_before = fixture.trace->update_count;
    const uint64_t allocations_before = SDEngine::Tests::GetThreadAllocationCount();
    fixture.RunFrame(1.0f / 30.0f);
    const uint64_t allocations_after = SDEngine::Tests::GetThreadAllocationCount();
    CHECK(allocations_after == allocations_before);
    CHECK(fixture.trace->update_count >= updates_before + 2); // FixedUpdate と Simulation が動いている
}

TEST_CASE("fixed update: the unscaled delta is the step divided by the time scale")
{
    for (const float time_scale : {0.5f, 1.0f, 2.0f})
    {
        CAPTURE(time_scale);
        Fixture fixture;
        fixture.runner->GetGameClock().SetTimeScale(time_scale);
        std::vector<float> unscaled_deltas;
        fixture.trace->hook = [&](FrameTiming, SystemContext& context) {
            unscaled_deltas.push_back(context.time.unscaled_delta_seconds);
        };
        for (uint32_t frame = 0; frame < 10; ++frame)
        {
            fixture.RunFrame(0.1f);
        }
        REQUIRE_FALSE(unscaled_deltas.empty());
        for (const float delta : unscaled_deltas)
        {
            CHECK(IsNear(delta, 0.02f / time_scale));
        }
    }
}

TEST_CASE("fixed update: a time scale of zero runs no step")
{
    CHECK(CountSteps(0.1f, 10, 0.0f) == 0);
}
