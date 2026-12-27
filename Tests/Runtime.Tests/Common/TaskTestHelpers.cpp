#include <chrono>
#include <thread>

#include <doctest/doctest.h>

#include "Common/TaskTestHelpers.h"
#include "Core/TaskScheduler.h"

namespace SDEngine::Tests
{
    void RunFrame(SDEngine::TaskScheduler& scheduler)
    {
        scheduler.BeginFrame();
        scheduler.RunTiming(SDEngine::FrameTiming::Initialization);
        scheduler.RunTiming(SDEngine::FrameTiming::FixedUpdate);
        scheduler.RunTiming(SDEngine::FrameTiming::Simulation);
        scheduler.RunTiming(SDEngine::FrameTiming::Presentation);
    }

    void PumpMainThreadUntil(SDEngine::TaskScheduler& scheduler, const std::function<bool()>& condition)
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (true)
        {
            scheduler.RunMainThreadQueue();
            if (condition())
            {
                return;
            }
            REQUIRE_MESSAGE(std::chrono::steady_clock::now() < deadline, "5 秒たっても条件が真にならなかった");
            std::this_thread::yield();
        }
    }
}
