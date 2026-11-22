#include <array>
#include <atomic>
#include <cstdint>
#include <exception>
#include <functional>
#include <latch>
#include <memory>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#include <doctest/doctest.h>

#include "Common/ChildProcess.h"
#include "Common/TaskTestHelpers.h"
#include "Core/Async.h"
#include "Core/FrameTiming.h"
#include "Core/OperationCanceledException.h"
#include "Core/SyncWait.h"
#include "Core/Task.h"
#include "Core/TaskCompletionSource.h"
#include "Core/TaskScheduler.h"
#include "Core/TaskVoid.h"
#include "Core/TerminateHandler.h"
#include "Core/Thread.h"
#include "Core/UnobservedExceptionHandler.h"

namespace
{
    SDEngine::Task<int32_t> WaitForNextFrame()
    {
        co_await SDEngine::Async::NextFrame();
        co_return 1;
    }

    template <typename T>
    SDEngine::TaskVoid ObserveAbandonment(SDEngine::Task<T> task, std::shared_ptr<uint32_t> resumes)
    {
        try
        {
            (void)co_await std::move(task);
        }
        catch (const SDEngine::OperationCanceledException&)
        {
        }
        ++*resumes;
    }

    SDEngine::TaskVoid ReceiveAll(std::vector<SDEngine::Task<int32_t>> tasks, std::shared_ptr<std::vector<int32_t>> out)
    {
        *out = co_await SDEngine::Async::WhenAll(std::move(tasks));
    }

    SDEngine::TaskVoid ReceiveTuple(SDEngine::Task<int32_t> number, SDEngine::Task<std::string> text,
                                    std::shared_ptr<std::tuple<int32_t, std::string>> out)
    {
        *out = co_await SDEngine::Async::WhenAll(std::move(number), std::move(text));
    }

    SDEngine::TaskVoid ReceiveAllError(std::vector<SDEngine::Task<int32_t>> tasks, std::shared_ptr<std::string> error)
    {
        try
        {
            (void)co_await SDEngine::Async::WhenAll(std::move(tasks));
            *error = "no exception";
        }
        catch (const std::runtime_error& exception)
        {
            *error = exception.what();
        }
    }

    SDEngine::TaskVoid ReceiveAllVoid(std::vector<SDEngine::Task<>> tasks, std::shared_ptr<bool> done)
    {
        co_await SDEngine::Async::WhenAll(std::move(tasks));
        *done = true;
    }

    struct AnyOutcome
    {
        bool done = false;
        uint32_t index = 99;
        int32_t value = 0;
    };

    SDEngine::TaskVoid ReceiveAny(std::vector<SDEngine::Task<int32_t>> tasks, std::shared_ptr<AnyOutcome> out)
    {
        const auto result = co_await SDEngine::Async::WhenAny(std::move(tasks));
        out->index = result.index;
        out->value = result.value;
        out->done = true;
    }

    SDEngine::TaskVoid ReceiveAnyIndex(std::vector<SDEngine::Task<>> tasks, std::shared_ptr<AnyOutcome> out)
    {
        out->index = co_await SDEngine::Async::WhenAny(std::move(tasks));
        out->done = true;
    }

    SDEngine::TaskVoid ReceiveAnyError(std::vector<SDEngine::Task<int32_t>> tasks, std::shared_ptr<std::string> error)
    {
        try
        {
            (void)co_await SDEngine::Async::WhenAny(std::move(tasks));
            *error = "no exception";
        }
        catch (const std::runtime_error& exception)
        {
            *error = exception.what();
        }
    }

    std::vector<std::string> reported_exceptions;

    void RecordUnobservedException(const std::exception_ptr& exception)
    {
        reported_exceptions.push_back(SDEngine::DescribeException(exception));
    }

    class ScopedUnobservedExceptionHandler
    {
      public:
        ScopedUnobservedExceptionHandler()
            : previous(SDEngine::SetUnobservedExceptionHandler(&RecordUnobservedException))
        {
            reported_exceptions.clear();
        }

        ~ScopedUnobservedExceptionHandler()
        {
            SDEngine::SetUnobservedExceptionHandler(this->previous);
        }

        ScopedUnobservedExceptionHandler(const ScopedUnobservedExceptionHandler&) = delete;
        ScopedUnobservedExceptionHandler& operator=(const ScopedUnobservedExceptionHandler&) = delete;

      private:
        SDEngine::UnobservedExceptionHandler previous;
    };

    struct CallbackResult
    {
        explicit CallbackResult(std::function<void()> on_construct)
        {
            on_construct();
        }
    };

    class ThrowingMove
    {
      public:
        explicit ThrowingMove(uint32_t remaining_moves) : remaining_moves(remaining_moves)
        {
        }

        ThrowingMove(ThrowingMove&& other) : remaining_moves(other.remaining_moves)
        {
            if (--this->remaining_moves == 0)
            {
                throw std::runtime_error("結果のムーブに失敗");
            }
        }

      private:
        uint32_t remaining_moves;
    };

    SDEngine::Task<ThrowingMove> ReturnThrowingMove(uint32_t moves_until_error)
    {
        co_return moves_until_error;
    }

    template <typename T>
    SDEngine::TaskVoid ReceiveMoveError(SDEngine::Task<T> task, std::shared_ptr<std::string> error)
    {
        try
        {
            (void)co_await std::move(task);
        }
        catch (const std::runtime_error& exception)
        {
            *error = exception.what();
        }
    }

    // 0: まだ届いていない、1: 待ちが終わった、2: OperationCanceledException が届いた。
    struct CancelOutcome
    {
        std::atomic<int32_t> result = 0;
        uint64_t frame = 0;
        bool in_simulation = false;
    };

    void RecordCancel(CancelOutcome& outcome)
    {
        const SDEngine::TaskScheduler& scheduler = SDEngine::TaskScheduler::GetCurrent();
        outcome.frame = scheduler.GetFrameCount();
        outcome.in_simulation = scheduler.HasRunTiming(SDEngine::FrameTiming::Simulation);
        outcome.result = 2;
    }

    SDEngine::TaskVoid DelayFrameCancelable(std::stop_token stop_token, std::shared_ptr<CancelOutcome> out)
    {
        try
        {
            co_await SDEngine::Async::DelayFrame(100, SDEngine::FrameTiming::Simulation, stop_token);
            out->result = 1;
        }
        catch (const SDEngine::OperationCanceledException&)
        {
            RecordCancel(*out);
        }
    }

    SDEngine::TaskVoid WaitUntilCancelable(std::stop_token stop_token, std::shared_ptr<CancelOutcome> out)
    {
        try
        {
            co_await SDEngine::Async::WaitUntil([] { return false; }, SDEngine::FrameTiming::Simulation, stop_token);
            out->result = 1;
        }
        catch (const SDEngine::OperationCanceledException&)
        {
            RecordCancel(*out);
        }
    }

    SDEngine::TaskVoid DelayCancelable(std::stop_token stop_token, std::shared_ptr<CancelOutcome> out)
    {
        try
        {
            co_await SDEngine::Async::Delay(std::chrono::hours(1), SDEngine::FrameTiming::Simulation, stop_token);
            out->result = 1;
        }
        catch (const SDEngine::OperationCanceledException&)
        {
            RecordCancel(*out);
        }
    }

    SDEngine::TaskVoid NextFrameCancelable(std::stop_token stop_token, std::shared_ptr<CancelOutcome> out)
    {
        try
        {
            co_await SDEngine::Async::NextFrame(SDEngine::FrameTiming::Simulation, stop_token);
            out->result = 1;
        }
        catch (const SDEngine::OperationCanceledException&)
        {
            RecordCancel(*out);
        }
    }

    SDEngine::TaskVoid SwitchToThreadPoolCancelable(std::stop_token stop_token, std::shared_ptr<CancelOutcome> out)
    {
        try
        {
            co_await SDEngine::Async::SwitchToThreadPool(stop_token);
            out->result = 1;
        }
        catch (const SDEngine::OperationCanceledException&)
        {
            out->result = 2;
        }
    }

    SDEngine::TaskVoid SwitchToMainThreadCancelable(std::stop_token stop_token, std::shared_ptr<CancelOutcome> out)
    {
        try
        {
            co_await SDEngine::Async::SwitchToThreadPool();
            co_await SDEngine::Async::SwitchToMainThread(SDEngine::FrameTiming::Simulation, stop_token);
            out->result = 1;
        }
        catch (const SDEngine::OperationCanceledException&)
        {
            out->result = 2;
        }
    }

    struct WorkerOutcome
    {
        bool done = false;
        int32_t value = 0;
        bool resumed_on_worker = false;
        bool returned_to_main = false;
    };

    SDEngine::TaskVoid ReceiveOnWorker(SDEngine::Task<int32_t> task, std::shared_ptr<WorkerOutcome> out)
    {
        out->value = co_await std::move(task);
        out->resumed_on_worker = SDEngine::TaskScheduler::GetCurrent().IsWorkerThread(std::this_thread::get_id());
        co_await SDEngine::Async::SwitchToMainThread();
        out->returned_to_main = SDEngine::TaskScheduler::GetCurrent().IsMainThread();
        out->done = true;
    }

    SDEngine::Task<int32_t> ReturnViaMainThread(int32_t value)
    {
        co_await SDEngine::Async::SwitchToThreadPool();
        co_await SDEngine::Async::SwitchToMainThread();
        co_return value;
    }

    SDEngine::Task<int32_t> ThrowAfterSwitch()
    {
        co_await SDEngine::Async::SwitchToThreadPool();
        throw std::runtime_error("sync wait failure");
        co_return 0;
    }

    SDEngine::Task<int32_t> ReturnImmediately()
    {
        co_return 1;
    }

    SDEngine::TaskVoid CallSyncWaitInTiming()
    {
        co_await SDEngine::Async::NextFrame();
        (void)SDEngine::SyncWait(ReturnImmediately());
    }

    SDEngine::TaskVoid CallSyncWaitAfterNestedTiming()
    {
        co_await SDEngine::Async::NextFrame(SDEngine::FrameTiming::Simulation);
        SDEngine::TaskScheduler::GetCurrent().RunTiming(SDEngine::FrameTiming::Initialization);
        (void)SDEngine::SyncWait(ReturnImmediately());
    }

    SDEngine::TaskVoid ReleaseWorkerFromSyncWait(std::shared_ptr<std::latch> waiting)
    {
        co_await SDEngine::Async::SwitchToMainThread();
        waiting->count_down();
    }

    SDEngine::TaskVoid ReceiveCompletionOnce(SDEngine::Task<int32_t> task, std::shared_ptr<int32_t> out)
    {
        *out = co_await std::move(task);
    }
}

TEST_CASE("TaskCompletionSource completes a Task from outside")  // 受け入れ条件 3
{
    SDEngine::TaskCompletionSource<int32_t> source;
    auto received = std::make_shared<int32_t>(0);
    [](SDEngine::Task<int32_t> task, std::shared_ptr<int32_t> out) -> SDEngine::TaskVoid {
        *out = co_await std::move(task);
    }(source.GetTask(), received).Forget();
    CHECK(*received == 0);
    CHECK(source.TrySetResult(7));
    CHECK(*received == 7);
    CHECK_FALSE(source.TrySetResult(8));  // 2 回目は false で、値は変わらない（D-ENG-55）
    CHECK_FALSE(source.TrySetCanceled());
    CHECK(*received == 7);
}

TEST_CASE("TaskCompletionSource completed before co_await returns the value without suspending")
{
    SDEngine::TaskCompletionSource<int32_t> source;
    CHECK(source.TrySetResult(3));
    auto received = std::make_shared<int32_t>(0);
    ReceiveCompletionOnce(source.GetTask(), received).Forget();
    CHECK(*received == 3);
}

TEST_CASE("TaskCompletionSource delivers an exception and a cancellation")
{
    SDEngine::TaskCompletionSource<int32_t> failing;
    auto error = std::make_shared<std::string>();
    ReceiveAllError(
        [&] {
            std::vector<SDEngine::Task<int32_t>> tasks;
            tasks.push_back(failing.GetTask());
            return tasks;
        }(),
        error)
        .Forget();
    CHECK(failing.TrySetException(std::make_exception_ptr(std::runtime_error("failed"))));
    CHECK(*error == "failed");

    SDEngine::TaskCompletionSource<> canceled;
    auto outcome = std::make_shared<CancelOutcome>();
    [](SDEngine::Task<> task, std::shared_ptr<CancelOutcome> out) -> SDEngine::TaskVoid {
        try
        {
            co_await std::move(task);
            out->result = 1;
        }
        catch (const SDEngine::OperationCanceledException&)
        {
            out->result = 2;
        }
    }(canceled.GetTask(), outcome).Forget();
    CHECK(canceled.TrySetCanceled());
    CHECK(outcome->result.load() == 2);
    CHECK_FALSE(canceled.TrySetResult());
}

TEST_CASE("TaskCompletionSource can be completed during result construction")
{
    const auto result =
        SDEngine::Tests::RunTestCaseInChildProcess("child: completion reenters during result construction");
    INFO(result.output);
    CHECK(result.exit_code == 0);
}

TEST_CASE("child: completion reenters during result construction")
{
    if (!SDEngine::Tests::PrepareChildTestCase())
    {
        return;
    }
    SDEngine::TaskScheduler scheduler;
    SDEngine::TaskCompletionSource<CallbackResult> source;
    auto task = source.GetTask();
    CHECK_FALSE(source.TrySetResult([&source] { CHECK(source.TrySetCanceled()); }));
    CHECK_THROWS_AS(SDEngine::SyncWait(std::move(task)), SDEngine::OperationCanceledException);
}

TEST_CASE("TaskCompletionSource stays pending when result construction throws")
{
    SDEngine::TaskScheduler scheduler;
    SDEngine::TaskCompletionSource<CallbackResult> source;
    auto task = source.GetTask();
    CHECK_THROWS_AS(source.TrySetResult([] { throw std::runtime_error("結果の構築に失敗"); }), std::runtime_error);
    CHECK(source.TrySetResult([] {}));
    CHECK_FALSE(source.TrySetResult([] { throw std::runtime_error("完了済みなので構築しない"); }));
    CHECK_NOTHROW(SDEngine::SyncWait(std::move(task)));
}

TEST_CASE("TaskCompletionSource resumes the awaiting side on the thread that completes it")  // D-ENG-28
{
    SDEngine::TaskScheduler scheduler;
    SDEngine::TaskCompletionSource<int32_t> source;
    auto outcome = std::make_shared<WorkerOutcome>();
    ReceiveOnWorker(source.GetTask(), outcome).Forget();

    auto completion = SDEngine::Async::RunOnThreadPool([&source] { source.TrySetResult(4); });
    SDEngine::Tests::PumpMainThreadUntil(scheduler, [&] { return outcome->done; });
    CHECK(outcome->value == 4);
    CHECK(outcome->resumed_on_worker);  // co_await のあとは元のスレッドに戻らない
    CHECK(outcome->returned_to_main);   // SwitchToMainThread() で戻れる
    SDEngine::SyncWait(std::move(completion));
}

TEST_CASE("TaskCompletionSource GetTask can be called only once")
{
    const SDEngine::Tests::ChildProcessResult result =
        SDEngine::Tests::RunTestCaseInChildProcess("child: TaskCompletionSource GetTask twice");

    INFO(result.output);
    CHECK(result.exit_code == 3);
    CHECK(result.output.find("GetTask") != std::string::npos);
}

TEST_CASE("child: TaskCompletionSource GetTask twice" * doctest::skip())
{
    if (!SDEngine::Tests::PrepareChildTestCase())
    {
        return;
    }
    SDEngine::TaskCompletionSource<int32_t> source;
    auto first = source.GetTask();
    auto second = source.GetTask();
}

TEST_CASE("WhenAll returns all results in the order of the tasks")  // 受け入れ条件 1
{
    std::array<SDEngine::TaskCompletionSource<int32_t>, 3> sources;
    std::vector<SDEngine::Task<int32_t>> tasks;
    for (auto& source : sources)
    {
        tasks.push_back(source.GetTask());
    }
    auto results = std::make_shared<std::vector<int32_t>>();
    ReceiveAll(std::move(tasks), results).Forget();
    sources[2].TrySetResult(30);  // 終わる順番を、並びの順番と変える
    sources[0].TrySetResult(10);
    CHECK(results->empty());
    sources[1].TrySetResult(20);
    CHECK(*results == std::vector<int32_t>{10, 20, 30});
}

TEST_CASE("WhenAll of different types returns a tuple")  // D-ENG-55
{
    SDEngine::TaskCompletionSource<int32_t> number;
    SDEngine::TaskCompletionSource<std::string> text;
    auto out = std::make_shared<std::tuple<int32_t, std::string>>();
    ReceiveTuple(number.GetTask(), text.GetTask(), out).Forget();
    text.TrySetResult("hello");
    CHECK(std::get<0>(*out) == 0);
    number.TrySetResult(5);
    CHECK(std::get<0>(*out) == 5);
    CHECK(std::get<1>(*out) == "hello");
}

TEST_CASE("WhenAll of Task<> completes when all of them finish")
{
    std::array<SDEngine::TaskCompletionSource<>, 2> sources;
    std::vector<SDEngine::Task<>> tasks;
    for (auto& source : sources)
    {
        tasks.push_back(source.GetTask());
    }
    auto done = std::make_shared<bool>(false);
    ReceiveAllVoid(std::move(tasks), done).Forget();
    sources[0].TrySetResult();
    CHECK_FALSE(*done);
    sources[1].TrySetResult();
    CHECK(*done);
}

TEST_CASE("WhenAll delivers exceptions while moving results into slots or the result vector")
{
    const ScopedUnobservedExceptionHandler scoped;
    // Task からの取り出しと WatchTask の一時格納のあと、スロットと vector へ順に移す。
    for (uint32_t moves_until_error : {3u, 4u})
    {
        CAPTURE(moves_until_error);
        std::vector<SDEngine::Task<ThrowingMove>> tasks;
        tasks.push_back(ReturnThrowingMove(moves_until_error));
        auto error = std::make_shared<std::string>();
        ReceiveMoveError(SDEngine::Async::WhenAll(std::move(tasks)), error).Forget();
        CHECK(*error == "結果のムーブに失敗");
    }
    CHECK(reported_exceptions.empty());
}

TEST_CASE("tuple WhenAll delivers exceptions while assembling or storing the tuple")
{
    const ScopedUnobservedExceptionHandler scoped;
    for (uint32_t moves_until_error : {4u, 5u})
    {
        CAPTURE(moves_until_error);
        auto error = std::make_shared<std::string>();
        ReceiveMoveError(SDEngine::Async::WhenAll(ReturnImmediately(), ReturnThrowingMove(moves_until_error)), error)
            .Forget();
        CHECK(*error == "結果のムーブに失敗");
    }
    CHECK(reported_exceptions.empty());
}

TEST_CASE("WhenAny delivers exceptions while constructing or storing the winning result")
{
    const ScopedUnobservedExceptionHandler scoped;
    for (uint32_t moves_until_error : {3u, 4u})
    {
        CAPTURE(moves_until_error);
        std::vector<SDEngine::Task<ThrowingMove>> tasks;
        tasks.push_back(ReturnThrowingMove(moves_until_error));
        auto error = std::make_shared<std::string>();
        ReceiveMoveError(SDEngine::Async::WhenAny(std::move(tasks)), error).Forget();
        CHECK(*error == "結果のムーブに失敗");
    }
    CHECK(reported_exceptions.empty());
}

TEST_CASE("WhenAll rethrows the first exception immediately")  // D-ENG-55
{
    const ScopedUnobservedExceptionHandler scoped;
    std::array<SDEngine::TaskCompletionSource<int32_t>, 3> sources;
    std::vector<SDEngine::Task<int32_t>> tasks;
    for (auto& source : sources)
    {
        tasks.push_back(source.GetTask());
    }
    auto error = std::make_shared<std::string>();
    ReceiveAllError(std::move(tasks), error).Forget();

    sources[0].TrySetException(std::make_exception_ptr(std::runtime_error("first")));
    CHECK(*error == "first");  // 残りが終わる前に届く
    CHECK(reported_exceptions.empty());

    sources[1].TrySetException(std::make_exception_ptr(std::runtime_error("second")));
    sources[2].TrySetCanceled();  // キャンセルは報告しない
    sources[2].TrySetResult(1);
    REQUIRE(reported_exceptions.size() == 1);
    CHECK(reported_exceptions[0].find("second") != std::string::npos);
    CHECK(*error == "first");
}

TEST_CASE("WhenAny returns the task that finished first")  // 受け入れ条件 2
{
    const ScopedUnobservedExceptionHandler scoped;
    std::array<SDEngine::TaskCompletionSource<int32_t>, 3> sources;
    std::vector<SDEngine::Task<int32_t>> tasks;
    for (auto& source : sources)
    {
        tasks.push_back(source.GetTask());
    }
    auto outcome = std::make_shared<AnyOutcome>();
    ReceiveAny(std::move(tasks), outcome).Forget();
    CHECK_FALSE(outcome->done);

    sources[1].TrySetResult(20);
    REQUIRE(outcome->done);
    CHECK(outcome->index == 1);
    CHECK(outcome->value == 20);
    CHECK(reported_exceptions.empty());

    // 負けたタスクは走らせ続け、その例外は「誰も受け取らなかった例外」の処理に 1 回届く（D-ENG-55）
    sources[0].TrySetException(std::make_exception_ptr(std::runtime_error("loser")));
    REQUIRE(reported_exceptions.size() == 1);
    CHECK(reported_exceptions[0].find("loser") != std::string::npos);

    sources[2].TrySetCanceled();  // キャンセルは報告しない
    CHECK(reported_exceptions.size() == 1);
    CHECK(outcome->index == 1);
}

TEST_CASE("WhenAny returns the remaining result after an incomplete source is destroyed")
{
    const int64_t frames_before = SDEngine::Detail::live_task_frame_count.load();
    std::optional<SDEngine::TaskCompletionSource<int32_t>> abandoned(std::in_place);
    SDEngine::TaskCompletionSource<int32_t> remaining;
    std::vector<SDEngine::Task<int32_t>> tasks;
    tasks.push_back(abandoned->GetTask());
    tasks.push_back(remaining.GetTask());
    auto outcome = std::make_shared<AnyOutcome>();
    ReceiveAny(std::move(tasks), outcome).Forget();

    abandoned.reset();
    CHECK_FALSE(outcome->done);
    CHECK(remaining.TrySetResult(23));
    CHECK(outcome->done);
    CHECK(outcome->index == 1);
    CHECK(outcome->value == 23);
    CHECK(SDEngine::Detail::live_task_frame_count.load() == frames_before);
}

TEST_CASE("WhenAny destroys its waiter when every incomplete source is destroyed")
{
    const int64_t frames_before = SDEngine::Detail::live_task_frame_count.load();
    std::optional<SDEngine::TaskCompletionSource<int32_t>> first(std::in_place);
    std::optional<SDEngine::TaskCompletionSource<int32_t>> second(std::in_place);
    std::vector<SDEngine::Task<int32_t>> tasks;
    tasks.push_back(first->GetTask());
    tasks.push_back(second->GetTask());
    auto resumes = std::make_shared<uint32_t>(0);
    ObserveAbandonment(SDEngine::Async::WhenAny(std::move(tasks)), resumes).Forget();

    first.reset();
    CHECK(resumes.use_count() == 2);
    second.reset();
    CHECK(*resumes == 0);
    CHECK(resumes.use_count() == 1);
    CHECK(SDEngine::Detail::live_task_frame_count.load() == frames_before);
}

TEST_CASE("WhenAny of Task<> returns only the index")  // D-ENG-55
{
    std::array<SDEngine::TaskCompletionSource<>, 2> sources;
    std::vector<SDEngine::Task<>> tasks;
    for (auto& source : sources)
    {
        tasks.push_back(source.GetTask());
    }
    auto outcome = std::make_shared<AnyOutcome>();
    ReceiveAnyIndex(std::move(tasks), outcome).Forget();
    sources[1].TrySetResult();
    CHECK(outcome->done);
    CHECK(outcome->index == 1);
    sources[0].TrySetResult();
    CHECK(outcome->index == 1);
}

TEST_CASE("WhenAny rethrows the exception of the task that finished first")
{
    std::array<SDEngine::TaskCompletionSource<int32_t>, 2> sources;
    std::vector<SDEngine::Task<int32_t>> tasks;
    for (auto& source : sources)
    {
        tasks.push_back(source.GetTask());
    }
    auto error = std::make_shared<std::string>();
    ReceiveAnyError(std::move(tasks), error).Forget();
    sources[1].TrySetException(std::make_exception_ptr(std::runtime_error("winner failed")));
    CHECK(*error == "winner failed");
}

TEST_CASE("destroying an incomplete TaskCompletionSource destroys its waiting coroutine") // D-ENG-66
{
    const int64_t frames_before = SDEngine::Detail::live_task_frame_count.load();
    auto resumes = std::make_shared<uint32_t>(0);
    {
        SDEngine::TaskCompletionSource<int32_t> source;
        ObserveAbandonment(source.GetTask(), resumes).Forget();
        CHECK(resumes.use_count() == 2);
    }
    CHECK(*resumes == 0);
    CHECK(resumes.use_count() == 1);
    CHECK(SDEngine::Detail::live_task_frame_count.load() == frames_before);
}

TEST_CASE("WhenAll destroys its waiter when an incomplete source is destroyed")
{
    const int64_t frames_before = SDEngine::Detail::live_task_frame_count.load();
    std::optional<SDEngine::TaskCompletionSource<int32_t>> abandoned(std::in_place);
    SDEngine::TaskCompletionSource<int32_t> remaining;
    std::vector<SDEngine::Task<int32_t>> tasks;
    tasks.push_back(abandoned->GetTask());
    tasks.push_back(remaining.GetTask());
    auto resumes = std::make_shared<uint32_t>(0);
    ObserveAbandonment(SDEngine::Async::WhenAll(std::move(tasks)), resumes).Forget();

    abandoned.reset();
    CHECK(resumes.use_count() == 1);
    CHECK(remaining.TrySetResult(23));
    CHECK(*resumes == 0);
    CHECK(SDEngine::Detail::live_task_frame_count.load() == frames_before);
}

TEST_CASE("destroying TaskScheduler destroys waiters through WhenAll and WhenAny") // D-ENG-66
{
    const int64_t frames_before = SDEngine::Detail::live_task_frame_count.load();
    auto resumes = std::make_shared<uint32_t>(0);
    SDEngine::TaskCompletionSource<int32_t> external;
    {
        SDEngine::TaskScheduler scheduler;
        std::vector<SDEngine::Task<int32_t>> tasks;
        tasks.push_back(WaitForNextFrame());
        tasks.push_back(WaitForNextFrame());
        SUBCASE("WhenAll with a pending external task")
        {
            tasks.push_back(external.GetTask());
            ObserveAbandonment(SDEngine::Async::WhenAll(std::move(tasks)), resumes).Forget();
        }
        SUBCASE("WhenAny with a pending external task")
        {
            tasks.push_back(external.GetTask());
            ObserveAbandonment(SDEngine::Async::WhenAny(std::move(tasks)), resumes).Forget();
        }
        SUBCASE("tuple WhenAll")
        {
            ObserveAbandonment(SDEngine::Async::WhenAll(std::move(tasks[0]), std::move(tasks[1])), resumes).Forget();
        }
        CHECK(resumes.use_count() == 2);
    }
    CHECK(*resumes == 0);
    CHECK(resumes.use_count() == 1);
    CHECK(external.TrySetResult(7));
    CHECK(*resumes == 0);
    CHECK(SDEngine::Detail::live_task_frame_count.load() == frames_before);
}

TEST_CASE("WhenAll with an empty list stops with Check")
{
    const SDEngine::Tests::ChildProcessResult result =
        SDEngine::Tests::RunTestCaseInChildProcess("child: WhenAll with an empty list");

    INFO(result.output);
    CHECK(result.exit_code == 3);
    CHECK(result.output.find("WhenAll") != std::string::npos);
}

TEST_CASE("child: WhenAll with an empty list" * doctest::skip())
{
    if (!SDEngine::Tests::PrepareChildTestCase())
    {
        return;
    }
    auto results = std::make_shared<std::vector<int32_t>>();
    ReceiveAll({}, results).Forget();
}

TEST_CASE("WhenAny with an empty list stops with Check")
{
    const SDEngine::Tests::ChildProcessResult result =
        SDEngine::Tests::RunTestCaseInChildProcess("child: WhenAny with an empty list");

    INFO(result.output);
    CHECK(result.exit_code == 3);
    CHECK(result.output.find("WhenAny") != std::string::npos);
}

TEST_CASE("child: WhenAny with an empty list" * doctest::skip())
{
    if (!SDEngine::Tests::PrepareChildTestCase())
    {
        return;
    }
    auto outcome = std::make_shared<AnyOutcome>();
    ReceiveAny({}, outcome).Forget();
}

TEST_CASE("stopping through stop_token delivers OperationCanceledException")  // 受け入れ条件 4
{
    SDEngine::TaskScheduler scheduler;
    std::stop_source stop_source;
    auto outcome = std::make_shared<CancelOutcome>();
    DelayFrameCancelable(stop_source.get_token(), outcome).Forget();

    SDEngine::Tests::RunFrame(scheduler);
    CHECK(outcome->result.load() == 0); // 止めるまでは待ち続ける

    stop_source.request_stop();
    scheduler.BeginFrame();
    scheduler.RunTiming(SDEngine::FrameTiming::Initialization);
    CHECK(outcome->result.load() == 0); // 気づくのは、待ちの段階を回すとき
    scheduler.RunTiming(SDEngine::FrameTiming::Simulation);
    CHECK(outcome->result.load() == 2);
    CHECK(outcome->frame == scheduler.GetFrameCount());
    CHECK(outcome->in_simulation);
}

TEST_CASE("every waiting function notices a stop_token in the timing")  // D-ENG-55
{
    SDEngine::TaskScheduler scheduler;
    std::stop_source stop_source;
    const std::stop_token token = stop_source.get_token();
    auto until = std::make_shared<CancelOutcome>();
    auto delay = std::make_shared<CancelOutcome>();
    auto next = std::make_shared<CancelOutcome>();
    WaitUntilCancelable(token, until).Forget();
    DelayCancelable(token, delay).Forget();
    NextFrameCancelable(token, next).Forget();

    stop_source.request_stop();
    SDEngine::Tests::RunFrame(scheduler);
    CHECK(until->result.load() == 2);
    CHECK(delay->result.load() == 2);
    CHECK(next->result.load() == 2);
}

TEST_CASE("a waiting function without a stop request is not canceled")
{
    SDEngine::TaskScheduler scheduler;
    std::stop_source stop_source;
    auto next = std::make_shared<CancelOutcome>();
    NextFrameCancelable(stop_source.get_token(), next).Forget();
    SDEngine::Tests::RunFrame(scheduler);
    CHECK(next->result.load() == 1);
}

TEST_CASE("switching threads notices a stop_token when it resumes")  // D-ENG-55
{
    SDEngine::TaskScheduler scheduler;
    std::stop_source stop_source;
    stop_source.request_stop();
    auto pool = std::make_shared<CancelOutcome>();
    SwitchToThreadPoolCancelable(stop_source.get_token(), pool).Forget();
    SDEngine::Tests::PumpMainThreadUntil(scheduler, [&] { return pool->result.load() != 0; });
    CHECK(pool->result.load() == 2);

    auto main_thread = std::make_shared<CancelOutcome>();
    SwitchToMainThreadCancelable(stop_source.get_token(), main_thread).Forget();
    SDEngine::Tests::PumpMainThreadUntil(scheduler, [&] { return main_thread->result.load() != 0; });
    CHECK(main_thread->result.load() == 2);
}

TEST_CASE("SyncWait returns the value of a Task that runs on a worker")
{
    SDEngine::TaskScheduler scheduler;
    CHECK(SDEngine::SyncWait(SDEngine::Async::RunOnThreadPool([] { return 5; })) == 5);
}

TEST_CASE("SyncWait on the main thread resumes SwitchToMainThread without advancing frames")  // D-ENG-55
{
    SDEngine::TaskScheduler scheduler;
    const uint64_t frame_count = scheduler.GetFrameCount();
    CHECK(SDEngine::SyncWait(ReturnViaMainThread(9)) == 9);
    CHECK(scheduler.GetFrameCount() == frame_count);
}

TEST_CASE("SyncWait rethrows the exception of the Task")
{
    SDEngine::TaskScheduler scheduler;
    CHECK_THROWS_WITH_AS(SDEngine::SyncWait(ThrowAfterSwitch()), "sync wait failure", std::runtime_error);
}

TEST_CASE("SyncWait of an already finished Task returns at once")
{
    SDEngine::TaskScheduler scheduler;
    CHECK(SDEngine::SyncWait(ReturnImmediately()) == 1);
}

TEST_CASE("SyncWait of Task<> returns when the Task finishes")
{
    SDEngine::TaskScheduler scheduler;
    SDEngine::SyncWait(SDEngine::Async::RunOnThreadPool([] {}));
}

TEST_CASE("SyncWait inside a timing stops with Check")  // D-ENG-55
{
    const SDEngine::Tests::ChildProcessResult result =
        SDEngine::Tests::RunTestCaseInChildProcess("child: SyncWait inside a timing");

    INFO(result.output);
    CHECK(result.exit_code == 3);
    CHECK(result.output.find("SyncWait") != std::string::npos);
}

TEST_CASE("child: SyncWait inside a timing" * doctest::skip())
{
    if (!SDEngine::Tests::PrepareChildTestCase())
    {
        return;
    }
    SDEngine::TaskScheduler scheduler;
    CallSyncWaitInTiming().Forget();
    SDEngine::Tests::RunFrame(scheduler);
}

TEST_CASE("SyncWait on a thread pool worker stops with Check") // D-ENG-67
{
    const auto result = SDEngine::Tests::RunTestCaseInChildProcess("child: SyncWait on a thread pool worker");

    INFO(result.output);
    CHECK(result.exit_code == 3);
    CHECK(result.output.find("[SDEngine] アサートの失敗: SyncWait をスレッドプールのワーカーから呼んだ") !=
          std::string::npos);
}

TEST_CASE("child: SyncWait on a thread pool worker")
{
    if (!SDEngine::Tests::PrepareChildTestCase())
    {
        return;
    }
    SDEngine::TaskScheduler scheduler;
    SDEngine::SyncWait(SDEngine::Async::RunOnThreadPool([] { (void)SDEngine::SyncWait(ReturnImmediately()); }));
}

TEST_CASE("SyncWait reports cancellation when a worker destroys its incomplete source")
{
    const auto result = SDEngine::Tests::RunTestCaseInChildProcess("child: SyncWait source destroyed by worker");
    INFO(result.output);
    CHECK(result.exit_code == 0);
}

TEST_CASE("child: SyncWait source destroyed by worker")
{
    if (!SDEngine::Tests::PrepareChildTestCase())
    {
        return;
    }
    SDEngine::TaskScheduler scheduler;
    SDEngine::TaskCompletionSource<int32_t> source;
    auto task = source.GetTask();
    auto waiting = std::make_shared<std::latch>(1);
    auto worker =
        SDEngine::StartThread("SyncWaitSource", [source = std::move(source), waiting](std::stop_token) mutable {
            auto owned_source = std::move(source);
            ReleaseWorkerFromSyncWait(waiting).Forget();
            // SyncWait が待つタスクを登録してから、切り替えの列を回したところで破棄する。
            waiting->wait();
        });
    CHECK_THROWS_AS(SDEngine::SyncWait(std::move(task)), SDEngine::OperationCanceledException);
}

TEST_CASE("SyncWait stops with Check after returning from a nested timing")
{
    const auto result = SDEngine::Tests::RunTestCaseInChildProcess("child: SyncWait after a nested timing");
    INFO(result.output);
    CHECK(result.exit_code == 3);
    CHECK(result.output.find("SyncWait を、段階") != std::string::npos);
}

TEST_CASE("child: SyncWait after a nested timing")
{
    if (!SDEngine::Tests::PrepareChildTestCase())
    {
        return;
    }
    SDEngine::TaskScheduler scheduler;
    CallSyncWaitAfterNestedTiming().Forget();
    scheduler.BeginFrame();
    scheduler.RunTiming(SDEngine::FrameTiming::Simulation);
}
