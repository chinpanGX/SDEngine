#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <thread>

#include <doctest/doctest.h>

#include "Common/TaskTestHelpers.h"
#include "Core/Async.h"
#include "Core/OperationCanceledException.h"
#include "Core/Task.h"
#include "Core/TaskScheduler.h"
#include "Core/TaskVoid.h"
#include "Core/ThreadPool.h"

TEST_CASE("worker count is the core count minus 3, at least 1")  // 受け入れ条件 2
{
    CHECK(SDEngine::Detail::CalculateWorkerCount(16) == 13);
    CHECK(SDEngine::Detail::CalculateWorkerCount(5) == 2);
    CHECK(SDEngine::Detail::CalculateWorkerCount(4) == 1);
    CHECK(SDEngine::Detail::CalculateWorkerCount(2) == 1);
    CHECK(SDEngine::Detail::CalculateWorkerCount(0) == 1);

    // コア数は論理プロセッサの数（D-ENG-55）
    const uint32_t logical = std::max(1u, std::thread::hardware_concurrency());
    CHECK(SDEngine::Detail::GetCoreCount() == logical);
    SDEngine::TaskScheduler scheduler;
    CHECK(scheduler.GetWorkerCount() == SDEngine::Detail::CalculateWorkerCount(logical));
}

namespace
{
    struct ThreadIds
    {
        std::thread::id worker;
        std::thread::id main;
        std::atomic<bool> done = false;
    };

    SDEngine::TaskVoid SwitchBackAndForth(std::shared_ptr<ThreadIds> ids)
    {
        co_await SDEngine::Async::SwitchToThreadPool();
        ids->worker = std::this_thread::get_id();
        co_await SDEngine::Async::SwitchToMainThread();
        ids->main = std::this_thread::get_id();
        ids->done = true;
    }

    SDEngine::TaskVoid ReceiveWorkerThreadId(std::shared_ptr<ThreadIds> ids)
    {
        ids->worker = co_await SDEngine::Async::RunOnThreadPool([] { return std::this_thread::get_id(); });
        ids->done = true;
    }

    struct SwitchCounts
    {
        std::atomic<int32_t> on_worker = 0;
        std::atomic<int32_t> on_main = 0;
    };

    SDEngine::TaskVoid CountSwitches(std::shared_ptr<SwitchCounts> counts)
    {
        co_await SDEngine::Async::SwitchToThreadPool();
        counts->on_worker.fetch_add(1);
        co_await SDEngine::Async::SwitchToMainThread();
        counts->on_main.fetch_add(1);
    }

    SDEngine::TaskVoid AddWorkerResult(std::shared_ptr<std::atomic<int32_t>> sum)
    {
        // 続きの登録と、ワーカーでの終わりが競合する（FR-TASK-01）。
        const int32_t value = co_await SDEngine::Async::RunOnThreadPool([] { return 21; });
        sum->fetch_add(value);
    }

    SDEngine::TaskVoid ReachMainQueue(std::shared_ptr<std::atomic<bool>> reached, std::shared_ptr<bool> resumed)
    {
        co_await SDEngine::Async::SwitchToThreadPool();
        reached->store(true);
        co_await SDEngine::Async::SwitchToMainThread();
        *resumed = true;
    }

    // 待たれる Task。ワーカーから SwitchToMainThread して、メインスレッドの列で止まる。
    SDEngine::Task<int32_t> WaitInMainQueue(std::shared_ptr<std::atomic<bool>> suspended)
    {
        suspended->store(true);
        co_await SDEngine::Async::SwitchToMainThread();
        co_return 1;
    }

    // Task を待つ Task。つながりが 2 段になる。
    SDEngine::Task<int32_t> AwaitInnerTask(std::shared_ptr<std::atomic<bool>> suspended)
    {
        co_return co_await WaitInMainQueue(suspended);
    }

    SDEngine::TaskVoid AwaitTaskInMainQueue(std::shared_ptr<std::atomic<bool>> reached,
                                            std::shared_ptr<std::atomic<bool>> suspended, std::shared_ptr<bool> resumed)
    {
        co_await SDEngine::Async::SwitchToThreadPool();
        reached->store(true);
        // 待たれる Task が列に残る。ワーカーで呼ぶので、SwitchToMainThread は列に積まれる。
        *resumed = co_await WaitInMainQueue(suspended) == 1;
    }

    SDEngine::TaskVoid AwaitNestedTaskInMainQueue(std::shared_ptr<std::atomic<bool>> reached,
                                                  std::shared_ptr<std::atomic<bool>> suspended,
                                                  std::shared_ptr<bool> resumed)
    {
        co_await SDEngine::Async::SwitchToThreadPool();
        reached->store(true);
        *resumed = co_await AwaitInnerTask(suspended) == 1;
    }

    int64_t LiveFrames()
    {
        return SDEngine::Detail::live_task_frame_count.load();
    }
}

TEST_CASE("SwitchToThreadPool moves to a worker and SwitchToMainThread comes back")  // 受け入れ条件 1
{
    SDEngine::TaskScheduler scheduler;  // 作ったスレッドがメインスレッド（D-ENG-55）
    auto ids = std::make_shared<ThreadIds>();
    SwitchBackAndForth(ids).Forget();
    SDEngine::Tests::PumpMainThreadUntil(scheduler, [&] { return ids->done.load(); });

    CHECK(scheduler.IsWorkerThread(ids->worker));
    CHECK(ids->main == std::this_thread::get_id());
}

TEST_CASE("RunOnThreadPool runs the function on a worker and returns its value")
{
    SDEngine::TaskScheduler scheduler;
    auto ids = std::make_shared<ThreadIds>();
    ReceiveWorkerThreadId(ids).Forget();
    SDEngine::Tests::PumpMainThreadUntil(scheduler, [&] { return ids->done.load(); });

    CHECK(scheduler.IsWorkerThread(ids->worker));
    CHECK(ids->worker != std::this_thread::get_id());
}

TEST_CASE("SwitchToMainThread on the main thread continues immediately")  // D-ENG-55
{
    SDEngine::TaskScheduler scheduler;
    auto continued = std::make_shared<bool>(false);
    [](std::shared_ptr<bool> out) -> SDEngine::TaskVoid {
        co_await SDEngine::Async::SwitchToMainThread();
        *out = true;
    }(continued).Forget();
    CHECK(*continued);  // 列を回さなくても続いている
}

TEST_CASE("destroying TaskScheduler stops the workers and drops queued continuations")  // D-ENG-55
{
    const int64_t frames_before = LiveFrames();
    auto reached = std::make_shared<std::atomic<bool>>(false);
    auto resumed = std::make_shared<bool>(false);
    {
        SDEngine::TaskScheduler scheduler;
        ReachMainQueue(reached, resumed).Forget();
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (!reached->load() && std::chrono::steady_clock::now() < deadline)
        {
            std::this_thread::yield();
        }
        REQUIRE(reached->load());
        // 列を回さずに破棄する
    }

    CHECK_FALSE(*resumed);
    CHECK(LiveFrames() == frames_before);  // 破棄した続きのフレームが漏れていない
    CHECK(reached.use_count() == 1);       // フレームが持っていた引数も消えている
}

namespace
{
    // 列を回さずにスケジューラを破棄して、待つ側のフレームも漏れず、二重に破棄されないことを確かめる。
    template <typename Starter>
    void CheckAwaitingFramesAreDestroyed(Starter start)
    {
        const int64_t frames_before = LiveFrames();
        auto reached = std::make_shared<std::atomic<bool>>(false);
        auto suspended = std::make_shared<std::atomic<bool>>(false);
        auto resumed = std::make_shared<bool>(false);
        {
            SDEngine::TaskScheduler scheduler;
            start(reached, suspended, resumed);
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            while (!suspended->load() && std::chrono::steady_clock::now() < deadline)
            {
                std::this_thread::yield();
            }
            REQUIRE(suspended->load());
            // 列を回さずに破棄する。待たれる Task の続きがメインスレッドの列に残っている
        }

        CHECK_FALSE(*resumed);
        CHECK(LiveFrames() == frames_before);  // 待つ側のフレームも、漏れずに破棄されている
        CHECK(reached.use_count() == 1);       // 待つ側のフレームが持っていた引数も消えている
        CHECK(suspended.use_count() == 1);     // 待たれる側のフレームの引数も消えている
        CHECK(resumed.use_count() == 1);
    }
}

TEST_CASE("destroying TaskScheduler also destroys the coroutine awaiting a queued Task")  // D-ENG-64
{
    CheckAwaitingFramesAreDestroyed([](auto reached, auto suspended, auto resumed) {
        AwaitTaskInMainQueue(reached, suspended, resumed).Forget();
    });
}

TEST_CASE("destroying TaskScheduler destroys a chain of awaiting Tasks")  // D-ENG-64
{
    CheckAwaitingFramesAreDestroyed([](auto reached, auto suspended, auto resumed) {
        AwaitNestedTaskInMainQueue(reached, suspended, resumed).Forget();
    });
}

namespace
{
    // 持ち主（呼んだ側の Task）が生きたまま、メインスレッドの列で止まる Task。
    SDEngine::Task<int32_t> RunThenWaitInMainQueue(std::shared_ptr<std::atomic<bool>> suspended)
    {
        co_await SDEngine::Async::SwitchToThreadPool();
        suspended->store(true);
        co_await SDEngine::Async::SwitchToMainThread();
        co_return 1;
    }

    SDEngine::TaskVoid ReceiveCanceled(SDEngine::Task<int32_t> task, std::shared_ptr<bool> canceled)
    {
        try
        {
            co_await std::move(task);
        }
        catch (const SDEngine::OperationCanceledException&)
        {
            *canceled = true;
        }
    }

    void WaitUntilSuspended(const std::shared_ptr<std::atomic<bool>>& suspended)
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (!suspended->load() && std::chrono::steady_clock::now() < deadline)
        {
            std::this_thread::yield();
        }
        REQUIRE(suspended->load());
    }
}

TEST_CASE("destroying TaskScheduler leaves a running Task to its owner, which destroys it")  // D-ENG-65
{
    const int64_t frames_before = LiveFrames();
    auto suspended = std::make_shared<std::atomic<bool>>(false);
    {
        SDEngine::Task<int32_t> task;
        {
            SDEngine::TaskScheduler scheduler;
            task = RunThenWaitInMainQueue(suspended);
            WaitUntilSuspended(suspended);
            // 列を回さずに破棄する。持ち主（task）は生きている
        }
        CHECK(LiveFrames() == frames_before + 1);  // 持ち主が生きているので、フレームは破棄されない
    }
    CHECK(LiveFrames() == frames_before);  // 持ち主の破棄で片付く（漏れも二重の破棄も無い）
    CHECK(suspended.use_count() == 1);
}

TEST_CASE("co_await on a running Task left by TaskScheduler throws OperationCanceledException")  // D-ENG-65
{
    const int64_t frames_before = LiveFrames();
    auto suspended = std::make_shared<std::atomic<bool>>(false);
    auto canceled = std::make_shared<bool>(false);
    {
        SDEngine::Task<int32_t> task;
        {
            SDEngine::TaskScheduler scheduler;
            task = RunThenWaitInMainQueue(suspended);
            WaitUntilSuspended(suspended);
        }
        CHECK(LiveFrames() == frames_before + 1);
        ReceiveCanceled(std::move(task), canceled).Forget();
    }
    CHECK(*canceled);
    CHECK(LiveFrames() == frames_before);
    CHECK(suspended.use_count() == 1);
}

TEST_CASE("the current scheduler is the one that was created")
{
    // 2 つ目を作ると Check で止まる（プログラムのバグ）ので、ここでは今のスケジューラが作ったものであることだけ確かめる。
    SDEngine::TaskScheduler scheduler;
    CHECK(&SDEngine::TaskScheduler::GetCurrent() == &scheduler);
}

TEST_CASE("1000 switches are resumed exactly once each")  // 取りこぼしと二重の再開が無い
{
    const int64_t frames_before = LiveFrames();
    {
        SDEngine::TaskScheduler scheduler;
        constexpr int32_t REPEAT_COUNT = 1000;
        auto counts = std::make_shared<SwitchCounts>();
        for (int32_t index = 0; index < REPEAT_COUNT; ++index)
        {
            CountSwitches(counts).Forget();
        }
        SDEngine::Tests::PumpMainThreadUntil(scheduler, [&] { return counts->on_main.load() == REPEAT_COUNT; });

        CHECK(counts->on_worker.load() == REPEAT_COUNT);
        CHECK(counts->on_main.load() == REPEAT_COUNT);
    }
    CHECK(LiveFrames() == frames_before);
}

TEST_CASE("a Task that finishes on a worker is awaited exactly once")  // FR-TASK-01 の競合
{
    const int64_t frames_before = LiveFrames();
    {
        SDEngine::TaskScheduler scheduler;
        constexpr int32_t REPEAT_COUNT = 1000;
        auto sum = std::make_shared<std::atomic<int32_t>>(0);
        for (int32_t index = 0; index < REPEAT_COUNT; ++index)
        {
            AddWorkerResult(sum).Forget();
        }
        SDEngine::Tests::PumpMainThreadUntil(scheduler, [&] { return sum->load() >= REPEAT_COUNT * 21; });
        CHECK(sum->load() == REPEAT_COUNT * 21);
    }
    CHECK(LiveFrames() == frames_before);
}
