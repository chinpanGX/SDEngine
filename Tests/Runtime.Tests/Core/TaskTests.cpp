#include <coroutine>
#include <cstdint>
#include <exception>
#include <memory>
#include <new>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

#include <doctest/doctest.h>

#include "Common/ChildProcess.h"
#include "Core/OperationCanceledException.h"
#include "Core/Task.h"
#include "Core/TaskVoid.h"
#include "Core/TerminateHandler.h"
#include "Core/UnobservedExceptionHandler.h"

namespace
{
    SDEngine::Task<int32_t> ReturnValue(int32_t value)
    {
        co_return value;
    }

    SDEngine::Task<int32_t> AddNested(int32_t a, int32_t b)
    {
        const int32_t x = co_await ReturnValue(a);
        const int32_t y = co_await ReturnValue(b);
        co_return x + y;
    }

    SDEngine::Task<> ThrowRuntimeError(std::string message)
    {
        throw std::runtime_error(message);
        co_return;
    }

    SDEngine::Task<> ThrowBadAlloc()
    {
        throw std::bad_alloc();
        co_return;
    }

    // コルーチンの引数は持ち主になる型を値で受ける（D-ENG-30）ので、結果の置き場所は shared_ptr で渡す。
    SDEngine::TaskVoid ReceiveSum(std::shared_ptr<int32_t> out)
    {
        *out = co_await AddNested(20, 22);
    }

    SDEngine::TaskVoid ReceiveException(std::shared_ptr<std::string> out)
    {
        try
        {
            co_await ThrowRuntimeError("boom");
        }
        catch (const std::runtime_error& error)
        {
            *out = error.what();
        }
    }

    std::vector<std::string> reported_exceptions;

    void RecordUnobservedException(const std::exception_ptr& exception)
    {
        reported_exceptions.push_back(SDEngine::DescribeException(exception));
    }

    // テストの間で、差し替えた処理が残らないようにする。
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

    SDEngine::TaskVoid ForgetRuntimeError()
    {
        throw std::runtime_error("forgotten");
        co_return;
    }

    SDEngine::TaskVoid ForgetCancellation()
    {
        throw SDEngine::OperationCanceledException();
        co_return;
    }

    // テストだけの待ち受け。止まったコルーチンのハンドルを外に渡し、テストが好きなときに再開する。
    struct ManualResume
    {
        std::coroutine_handle<>* out;

        bool await_ready() const noexcept
        {
            return false;
        }

        void await_suspend(std::coroutine_handle<> handle) const noexcept
        {
            *out = handle;
        }

        void await_resume() const noexcept
        {
        }
    };

    SDEngine::Task<> SuspendThenThrow(std::coroutine_handle<>* handle, std::shared_ptr<bool> resumed)
    {
        co_await ManualResume{handle};
        *resumed = true;
        throw std::runtime_error("discarded");
    }

    SDEngine::Task<int32_t> SuspendThenReturn(std::coroutine_handle<>* handle)
    {
        co_await ManualResume{handle};
        co_return 7;
    }

    SDEngine::TaskVoid AwaitTwice(std::shared_ptr<int32_t> out)
    {
        SDEngine::Task<int32_t> task = ReturnValue(5);
        *out += co_await task;
        *out += co_await task;  // 2 回目はプログラムのバグ
    }

    SDEngine::TaskVoid ReceiveAfterSuspend(std::coroutine_handle<>* handle, std::shared_ptr<int32_t> out)
    {
        *out = co_await SuspendThenReturn(handle);
    }

    int64_t LiveFrames()
    {
        return SDEngine::Detail::live_task_frame_count.load();
    }

}

static_assert(!std::is_copy_constructible_v<SDEngine::Task<int32_t>>);
static_assert(std::is_move_constructible_v<SDEngine::Task<int32_t>>);
static_assert(std::is_base_of_v<std::exception, SDEngine::OperationCanceledException>);

TEST_CASE("Task returns a value through nested co_await")  // 受け入れ条件 1、2
{
    auto sum = std::make_shared<int32_t>(0);
    ReceiveSum(sum).Forget();
    CHECK(*sum == 42);  // スレッドを切り替えないので、呼んだ時点で最後まで進む
}

TEST_CASE("an exception thrown in a Task is rethrown at co_await")  // 受け入れ条件 3
{
    auto message = std::make_shared<std::string>();
    ReceiveException(message).Forget();
    CHECK(*message == "boom");
}

TEST_CASE("Forget reports exceptions to the replaced handler, except cancellation")  // 受け入れ条件 4
{
    const ScopedUnobservedExceptionHandler scoped;
    ForgetRuntimeError().Forget();
    ForgetCancellation().Forget();

    REQUIRE(reported_exceptions.size() == 1);
    CHECK(reported_exceptions[0].find("forgotten") != std::string::npos);
}

TEST_CASE("unhandled_exception rethrows std::bad_alloc without storing it")  // D-ENG-41
{
    const int64_t before = LiveFrames();
    CHECK_THROWS_AS([] { auto task = ThrowBadAlloc(); }(), std::bad_alloc);
    CHECK(LiveFrames() == before);  // 投げ直しても、フレームが漏れない
}

TEST_CASE("a Task destroyed without co_await keeps running and reports its exception")  // D-ENG-55
{
    const ScopedUnobservedExceptionHandler scoped;
    const int64_t before = LiveFrames();
    std::coroutine_handle<> handle;
    auto resumed = std::make_shared<bool>(false);
    {
        auto task = SuspendThenThrow(&handle, resumed);  // 止まったまま、co_await せずに破棄する
    }
    CHECK(reported_exceptions.empty());
    CHECK(LiveFrames() == before + 1);  // 手放されたタスクは、走り続けるのでフレームが残る
    handle.resume();
    CHECK(*resumed);
    REQUIRE(reported_exceptions.size() == 1);
    CHECK(reported_exceptions[0].find("discarded") != std::string::npos);
    CHECK(LiveFrames() == before);  // 終わると、フレームが自分を消す

    {
        auto finished = ThrowRuntimeError("finished");  // 終わったあとで破棄しても渡す
    }
    CHECK(reported_exceptions.size() == 2);
    CHECK(LiveFrames() == before);
}

TEST_CASE("a Task destroyed after cancellation does not report it")  // D-ENG-55
{
    const ScopedUnobservedExceptionHandler scoped;
    {
        auto finished = []() -> SDEngine::Task<> {
            throw SDEngine::OperationCanceledException();
            co_return;
        }();
    }
    CHECK(reported_exceptions.empty());
}

TEST_CASE("a suspended Task resumes its awaiting coroutine once and frees its frame")
{
    const int64_t before = LiveFrames();
    std::coroutine_handle<> handle;
    auto out = std::make_shared<int32_t>(0);
    ReceiveAfterSuspend(&handle, out).Forget();
    CHECK(*out == 0);
    handle.resume();
    CHECK(*out == 7);
    CHECK(LiveFrames() == before);
}

TEST_CASE("SetUnobservedExceptionHandler returns the previous handler and nullptr restores the default")  // D-ENG-55
{
    const auto previous = SDEngine::SetUnobservedExceptionHandler(&RecordUnobservedException);
    CHECK(SDEngine::SetUnobservedExceptionHandler(nullptr) == &RecordUnobservedException);
    CHECK(SDEngine::SetUnobservedExceptionHandler(nullptr) == nullptr);
    SDEngine::SetUnobservedExceptionHandler(previous);
}

// 2 回目の co_await は Check で止まる（プロセスが終わる）ので、子プロセスで実行する。
TEST_CASE("child: co_await on a Task twice" * doctest::skip())
{
    if (!SDEngine::Tests::PrepareChildTestCase())
    {
        return;
    }
    auto out = std::make_shared<int32_t>(0);
    AwaitTwice(out).Forget();
}

TEST_CASE("co_await on a Task twice stops with Check")
{
    const SDEngine::Tests::ChildProcessResult result =
        SDEngine::Tests::RunTestCaseInChildProcess("child: co_await on a Task twice");

    INFO(result.output);
    CHECK(result.exit_code == 3);
    CHECK(result.output.find("2 回 co_await") != std::string::npos);
}

TEST_CASE("OperationCanceledException describes itself")
{
    const std::string text =
        SDEngine::DescribeException(std::make_exception_ptr(SDEngine::OperationCanceledException()));
    CHECK(text.find("operation canceled") != std::string::npos);
}

// 既定の処理は標準エラーに書く。出力を確かめるので、子プロセスで実行する。
TEST_CASE("child: default unobserved exception handler logs" * doctest::skip())
{
    if (!SDEngine::Tests::PrepareChildTestCase())
    {
        return;
    }
    ForgetRuntimeError().Forget();
}

TEST_CASE("the default unobserved exception handler writes the exception to the error log")
{
    const SDEngine::Tests::ChildProcessResult result =
        SDEngine::Tests::RunTestCaseInChildProcess("child: default unobserved exception handler logs");

    INFO(result.output);
    CHECK(result.exit_code == 0);
    CHECK(result.output.find("[ERROR]") != std::string::npos);
    CHECK(result.output.find("runtime_error") != std::string::npos);
    CHECK(result.output.find("forgotten") != std::string::npos);
}
