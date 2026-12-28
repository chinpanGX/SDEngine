#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <thread>
#include <type_traits>

#include <doctest/doctest.h>

#include "Common/TaskTestHelpers.h"
#include "Core/Async.h"
#include "Core/FrameTiming.h"
#include "Core/Task.h"
#include "Core/TaskScheduler.h"
#include "Core/TaskVoid.h"

namespace
{
    // 再開したことだけを旗で知らせ、どのフレームのどの段階だったかは、テストの側で 1 段階ずつ回して調べる。
    SDEngine::TaskVoid WaitFrames(std::shared_ptr<bool> done)
    {
        co_await SDEngine::Async::DelayFrame(3);
        *done = true;
    }

    SDEngine::TaskVoid WaitTiming(SDEngine::FrameTiming timing, std::shared_ptr<bool> done)
    {
        co_await SDEngine::Async::WaitForTiming(timing);
        *done = true;
    }

    SDEngine::TaskVoid WaitNextFrame(std::shared_ptr<bool> done,
                                     SDEngine::FrameTiming timing = SDEngine::FrameTiming::Simulation)
    {
        co_await SDEngine::Async::NextFrame(timing);
        *done = true;
    }

    SDEngine::TaskVoid WaitTwice(SDEngine::FrameTiming timing, std::shared_ptr<int32_t> count)
    {
        co_await SDEngine::Async::WaitForTiming(timing);
        ++*count;
        co_await SDEngine::Async::WaitForTiming(timing);
        ++*count;
    }

    SDEngine::TaskVoid WaitDelay(std::chrono::nanoseconds duration, std::shared_ptr<bool> done)
    {
        co_await SDEngine::Async::Delay(duration);
        *done = true;
    }

    SDEngine::TaskVoid WaitUntilFlag(std::shared_ptr<bool> flag, std::shared_ptr<uint64_t> resumed_frame)
    {
        co_await SDEngine::Async::WaitUntil([flag] { return *flag; });
        *resumed_frame = SDEngine::TaskScheduler::GetCurrent().GetFrameCount();
    }

    SDEngine::TaskVoid WaitWhileFlag(std::shared_ptr<bool> flag, std::shared_ptr<uint64_t> resumed_frame)
    {
        co_await SDEngine::Async::WaitWhile([flag] { return *flag; });
        *resumed_frame = SDEngine::TaskScheduler::GetCurrent().GetFrameCount();
    }

    SDEngine::TaskVoid SwitchFromWorker(std::shared_ptr<bool> done)
    {
        co_await SDEngine::Async::SwitchToThreadPool();
        co_await SDEngine::Async::SwitchToMainThread();
        *done = true;
    }

    constexpr SDEngine::FrameTiming ALL_TIMINGS[] = {
        SDEngine::FrameTiming::Initialization,
        SDEngine::FrameTiming::FixedUpdate,
        SDEngine::FrameTiming::Simulation,
        SDEngine::FrameTiming::Presentation,
    };
}

TEST_CASE("DelayFrame(3) resumes exactly three frames later")
{
    SDEngine::TaskScheduler scheduler;
    SDEngine::Tests::RunFrame(scheduler);
    const uint64_t start = scheduler.GetFrameCount();
    auto done = std::make_shared<bool>(false);
    WaitFrames(done).Forget();

    uint64_t resumed_frame = 0;
    for (int32_t i = 0; i < 5 && !*done; ++i)
    {
        SDEngine::Tests::RunFrame(scheduler);
        resumed_frame = scheduler.GetFrameCount();
    }
    REQUIRE(*done);
    CHECK(resumed_frame == start + 3);
}

TEST_CASE("WaitForTiming resumes in the requested timing")
{
    for (const SDEngine::FrameTiming target : ALL_TIMINGS)
    {
        SDEngine::TaskScheduler scheduler;
        auto done = std::make_shared<bool>(false);
        WaitTiming(target, done).Forget();

        scheduler.BeginFrame();
        for (const SDEngine::FrameTiming timing : ALL_TIMINGS)
        {
            // 指定した段階を回すまでは再開せず、回したときに再開する
            CHECK(*done == (timing > target));
            scheduler.RunTiming(timing);
            CHECK(*done == (timing >= target));
        }
    }
}

TEST_CASE("Delay does not resume before the requested time")
{
    SDEngine::TaskScheduler scheduler;
    const std::chrono::milliseconds delay(50);
    auto done = std::make_shared<bool>(false);
    const auto start = std::chrono::steady_clock::now();
    WaitDelay(delay, done).Forget();

    const auto deadline = start + std::chrono::seconds(5);
    auto resumed_at = start;
    while (!*done && std::chrono::steady_clock::now() < deadline)
    {
        SDEngine::Tests::RunFrame(scheduler);
        if (*done)
        {
            resumed_at = std::chrono::steady_clock::now();
        }
        std::this_thread::yield();
    }
    REQUIRE(*done);
    CHECK(resumed_at - start >= delay);
}

TEST_CASE("WaitUntil resumes in the frame where the condition became true")
{
    SDEngine::TaskScheduler scheduler;
    auto flag = std::make_shared<bool>(false);
    auto resumed_frame = std::make_shared<uint64_t>(0);
    WaitUntilFlag(flag, resumed_frame).Forget();

    while (scheduler.GetFrameCount() < 4)
    {
        SDEngine::Tests::RunFrame(scheduler);
    }
    CHECK(*resumed_frame == 0);
    *flag = true;
    SDEngine::Tests::RunFrame(scheduler);
    CHECK(scheduler.GetFrameCount() == 5);
    CHECK(*resumed_frame == 5);
}

TEST_CASE("WaitWhile resumes in the frame where the condition became false")
{
    SDEngine::TaskScheduler scheduler;
    auto flag = std::make_shared<bool>(true);
    auto resumed_frame = std::make_shared<uint64_t>(0);
    WaitWhileFlag(flag, resumed_frame).Forget();

    while (scheduler.GetFrameCount() < 4)
    {
        SDEngine::Tests::RunFrame(scheduler);
    }
    CHECK(*resumed_frame == 0);
    *flag = false;
    SDEngine::Tests::RunFrame(scheduler);
    CHECK(*resumed_frame == 5);
}

TEST_CASE("WaitForTiming resumes in the same frame if the timing has not run yet")
{
    SDEngine::TaskScheduler scheduler;
    {
        // Simulation をまだ回していなければ、同じフレームの Simulation で再開する
        scheduler.BeginFrame();
        scheduler.RunTiming(SDEngine::FrameTiming::Initialization);
        const uint64_t frame = scheduler.GetFrameCount();
        auto done = std::make_shared<bool>(false);
        WaitTiming(SDEngine::FrameTiming::Simulation, done).Forget();
        CHECK_FALSE(*done);
        scheduler.RunTiming(SDEngine::FrameTiming::Simulation);
        CHECK(*done);
        CHECK(scheduler.GetFrameCount() == frame);
        scheduler.RunTiming(SDEngine::FrameTiming::Presentation);
    }
    {
        // Simulation を回したあとなら、次のフレームの Simulation で再開する
        scheduler.BeginFrame();
        scheduler.RunTiming(SDEngine::FrameTiming::Initialization);
        scheduler.RunTiming(SDEngine::FrameTiming::Simulation);
        const uint64_t frame = scheduler.GetFrameCount();
        auto done = std::make_shared<bool>(false);
        WaitTiming(SDEngine::FrameTiming::Simulation, done).Forget();
        scheduler.RunTiming(SDEngine::FrameTiming::Presentation);
        CHECK_FALSE(*done);

        scheduler.BeginFrame();
        scheduler.RunTiming(SDEngine::FrameTiming::Initialization);
        CHECK_FALSE(*done);
        scheduler.RunTiming(SDEngine::FrameTiming::Simulation);
        CHECK(*done);
        CHECK(scheduler.GetFrameCount() == frame + 1);
        scheduler.RunTiming(SDEngine::FrameTiming::Presentation);
    }
    {
        // NextFrame() は、まだ回していない段階でも、同じフレームでは再開しない
        scheduler.BeginFrame();
        scheduler.RunTiming(SDEngine::FrameTiming::Initialization);
        auto done = std::make_shared<bool>(false);
        WaitNextFrame(done).Forget();
        scheduler.RunTiming(SDEngine::FrameTiming::Simulation);
        scheduler.RunTiming(SDEngine::FrameTiming::Presentation);
        CHECK_FALSE(*done);
        SDEngine::Tests::RunFrame(scheduler);
        CHECK(*done);
    }
}

TEST_CASE("a wait registered while running a timing resumes in the next run of that timing") // 無限ループにしない
{
    SDEngine::TaskScheduler scheduler;
    auto count = std::make_shared<int32_t>(0);
    WaitTwice(SDEngine::FrameTiming::Simulation, count).Forget();

    SDEngine::Tests::RunFrame(scheduler);
    CHECK(*count == 1);
    SDEngine::Tests::RunFrame(scheduler);
    CHECK(*count == 2);
}

TEST_CASE("the default timing is Simulation, also for SwitchToMainThread from a worker")
{
    SDEngine::TaskScheduler scheduler;
    {
        auto done = std::make_shared<bool>(false);
        scheduler.BeginFrame();
        scheduler.RunTiming(SDEngine::FrameTiming::Initialization);
        WaitNextFrame(done).Forget();
        scheduler.RunTiming(SDEngine::FrameTiming::Simulation);
        CHECK_FALSE(*done); // 呼んだフレームでは再開しない
        scheduler.RunTiming(SDEngine::FrameTiming::Presentation);

        scheduler.BeginFrame();
        scheduler.RunTiming(SDEngine::FrameTiming::Initialization);
        CHECK_FALSE(*done);
        scheduler.RunTiming(SDEngine::FrameTiming::Simulation);
        CHECK(*done);
        scheduler.RunTiming(SDEngine::FrameTiming::Presentation);
    }
    {
        auto done = std::make_shared<bool>(false);
        SwitchFromWorker(done).Forget();
        // 続きが列に積まれるまで、フレームを回し続ける。Initialization と Presentation では再開せず、Simulation
        // で再開する
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        bool done_in_simulation = false;
        while (!*done && std::chrono::steady_clock::now() < deadline)
        {
            scheduler.BeginFrame();
            scheduler.RunTiming(SDEngine::FrameTiming::Initialization);
            CHECK_FALSE(*done);
            scheduler.RunTiming(SDEngine::FrameTiming::Simulation);
            done_in_simulation = *done;
            scheduler.RunTiming(SDEngine::FrameTiming::Presentation);
            CHECK(*done == done_in_simulation); // Presentation では再開しない
            std::this_thread::yield();
        }
        REQUIRE(done_in_simulation); // Simulation で再開した
    }
}

TEST_CASE("destroying TaskScheduler destroys the coroutines waiting for a timing")
{
    const int64_t frames_before = SDEngine::Detail::live_task_frame_count.load();
    auto done = std::make_shared<bool>(false);
    {
        SDEngine::TaskScheduler scheduler;
        WaitFrames(done).Forget();
        // 回さずに破棄する
    }
    CHECK_FALSE(*done);
    CHECK(SDEngine::Detail::live_task_frame_count.load() == frames_before);
    CHECK(done.use_count() == 1);
}

TEST_CASE("fixed update: a wait resumes in the second run of the same frame")
{
    SDEngine::TaskScheduler scheduler;
    scheduler.BeginFrame();
    scheduler.RunTiming(SDEngine::FrameTiming::FixedUpdate);
    auto waited = std::make_shared<bool>(false);
    auto next_frame = std::make_shared<bool>(false);
    WaitTiming(SDEngine::FrameTiming::FixedUpdate, waited).Forget();
    WaitNextFrame(next_frame, SDEngine::FrameTiming::FixedUpdate).Forget();
    CHECK_FALSE(*waited);
    CHECK_FALSE(*next_frame);

    scheduler.RunTiming(SDEngine::FrameTiming::FixedUpdate); // 同じフレームの 2 つ目の刻み
    CHECK(*waited);
    CHECK_FALSE(*next_frame); // NextFrame は、刻みではなくフレームを数える

    scheduler.BeginFrame();
    scheduler.RunTiming(SDEngine::FrameTiming::FixedUpdate);
    CHECK(*next_frame);
}

TEST_CASE("fixed update: two waits take two runs")
{
    SDEngine::TaskScheduler scheduler;
    auto count = std::make_shared<int32_t>(0);
    WaitTwice(SDEngine::FrameTiming::FixedUpdate, count).Forget();
    scheduler.BeginFrame();
    scheduler.RunTiming(SDEngine::FrameTiming::FixedUpdate);
    CHECK(*count == 1); // 再開した続きが積んだ待ちは、同じ回では再開しない
    scheduler.RunTiming(SDEngine::FrameTiming::FixedUpdate);
    CHECK(*count == 2);
}

static_assert(!std::is_same_v<decltype(SDEngine::Async::NextFrame()), SDEngine::Task<>>); // 確保しない待ち受けの型
