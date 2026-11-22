# FR-TASK-01 タスクの型と例外の受け渡し

| 項目 | 内容 |
|---|---|
| まとまり | [02 描画の基盤](../02_描画の基盤.md) |
| 仕様書 | [03_非同期処理](../../仕様書/基盤/03_非同期処理.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[03_非同期処理](../../仕様書/基盤/03_非同期処理.md) §2、§3）、決定記録（D-ENG-24、D-ENG-28、D-ENG-29、D-ENG-30、D-ENG-41、D-ENG-55）、[coding-style](../../rules/coding-style.md) から作った。テクスチャと glTF の読み込み、シェーダのコンパイルより先に作る。単体テストは C++ の単体テスト（FR-TST-02）で書く。

### 受け入れ条件（仕様書のまま）

単体テストが通る:

1. 値を返す。
2. `co_await` を入れ子にする。
3. 例外が `co_await` した側に届く。
4. `.Forget()` の例外が差し替えた処理に届き、キャンセルの例外は届かない。

### 作るファイルとクラス

置き場所は `Runtime/Core/`（D-ENG-28）。Core の部品なので `SDEngine` の直下に置く（D-ENG-45）。

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Core | `Core/Task.h` | `class [[nodiscard]] SDEngine::Task<T = void>` | コルーチンの戻り値の型。`Task<>` は `Task<void>`。`[[nodiscard]]` なので、受け取らずに捨てると警告（C4834）になり、L0 が FAIL になる（D-ENG-44、D-ENG-55）。呼んだ時点で動き出す（`initial_suspend` は止まらない）。ムーブだけできる。`co_await` は 1 回だけで、2 回目は `SDEngine::Check` で止める（プログラムのバグ）。終わったら、待っている側を再開する（`final_suspend` で続きへ移る）。`T` が `void` のときだけのメンバは `requires` 節で分ける（D-ENG-29）。`T` に `string_view` と `span` を使わない（D-ENG-30） |
| Core | `Core/Task.h` | `Task<T>::promise_type` | 結果か `std::exception_ptr` を持ち、`co_await` した側の `await_resume` で返すか投げ直す。`unhandled_exception()` は、先頭で `std::bad_alloc` を保存せずに投げ直し、ほかの例外を保存する（D-ENG-41）。状態（動いている、待たれている、手放された、終わった）を `std::atomic` で持つ |
| Core | `Core/Task.h` | `Task<T>::~Task()` | `co_await` せずに破棄したとき（D-ENG-55）: まだ動いていれば「手放された」にして走らせ続け、終わったときに `final_suspend` でフレームが自分を消す。結果は捨て、例外があれば `OperationCanceledException` 以外を「誰も受け取らなかった例外」の処理に渡す。すでに終わっていれば、同じ扱いで例外を渡してからフレームを消す |
| Core | `Core/TaskVoid.h` | `SDEngine::TaskVoid` | 待たずに走らせるコルーチンの戻り値。`[[nodiscard]]` を付け、`.Forget()` を呼ぶ形にする（[coding-style](../../rules/coding-style.md)）。`unhandled_exception()` は、`std::bad_alloc` を投げ直し、`OperationCanceledException` は何もせず、ほかの例外を「誰も受け取らなかった例外」の処理に渡す（D-ENG-24 の「非同期のタスク」の境目） |
| Core | `Core/OperationCanceledException.h` | `SDEngine::OperationCanceledException` | キャンセルされた処理が投げる例外（FR-TASK-04 でも使う）。`std::exception` を継承し、`what()` は固定の文（`"operation canceled"`）を返す（D-ENG-55）。`DescribeException()` が型の名前と `what()` をログに書けるようにするため |
| Core | `Core/UnobservedExceptionHandler.h/.cpp` | `SDEngine::SetUnobservedExceptionHandler()`、`Detail::ReportUnobservedException()` | 誰も受け取らなかった例外の処理。既定の処理は `SDEngine::DescribeException()` の文をエラーのログに書く。差し替えは `SetAssertionHandler` と同じ形（D-ENG-55）: 関数ポインタ `using UnobservedExceptionHandler = void (*)(const std::exception_ptr&)` を受け、前の処理を返す。`nullptr` を渡すと既定に戻る。どのスレッドからも呼ばれるので `std::atomic<UnobservedExceptionHandler>` で持つ |

- 例外を捕まえる所は、[coding-style](../../rules/coding-style.md) の境目の書き方（`catch (const std::bad_alloc&) { throw; }` のあとに `catch (...)`）だけにする（D-ENG-41）。
- ログは「画面クリアと三角形」で作る `Core/Log`（FR-RHI-01 の `SDEngine::LogError`）に書く。

### 手順

1. `OperationCanceledException` と `UnobservedExceptionHandler` を作る。
2. `Task<T>` と `TaskVoid` の空のスタブ（`co_return` だけ通る形）でビルドを通し、下のテストを書いて失敗を確かめる（[development-rules](../../development-rules.md) §4）。
3. `Task<T>` を作る。値、入れ子、例外の順にテストを通す。
4. `TaskVoid` と `.Forget()`、例外の処理への受け渡しを作る。
5. `co_await` せずに破棄した `Task` の扱い（走らせ続け、例外を渡す）を作り、テストを通す。
6. `RunTests.bat` を Debug と Release で実行する。

### テストコード（`Tests/Runtime.Tests/Core/`）

```cpp
// Core/TaskTests.cpp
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
        bool await_ready() const noexcept { return false; }
        void await_suspend(std::coroutine_handle<> handle) const noexcept { *out = handle; }
        void await_resume() const noexcept {}
    };

    SDEngine::Task<> SuspendThenThrow(std::coroutine_handle<>* handle, std::shared_ptr<bool> resumed)
    {
        co_await ManualResume{handle};
        *resumed = true;
        throw std::runtime_error("discarded");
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
    reported_exceptions.clear();
    const auto previous = SDEngine::SetUnobservedExceptionHandler(&RecordUnobservedException);
    ForgetRuntimeError().Forget();
    ForgetCancellation().Forget();
    SDEngine::SetUnobservedExceptionHandler(previous);

    REQUIRE(reported_exceptions.size() == 1);
    CHECK(reported_exceptions[0].find("forgotten") != std::string::npos);
}

TEST_CASE("unhandled_exception rethrows std::bad_alloc without storing it")  // D-ENG-41
{
    CHECK_THROWS_AS(ThrowBadAlloc(), std::bad_alloc);  // ThrowBadAlloc は throw std::bad_alloc() だけの Task<>
}

TEST_CASE("a Task destroyed without co_await keeps running and reports its exception")  // D-ENG-55
{
    reported_exceptions.clear();
    const auto previous = SDEngine::SetUnobservedExceptionHandler(&RecordUnobservedException);
    std::coroutine_handle<> handle;
    auto resumed = std::make_shared<bool>(false);
    {
        auto task = SuspendThenThrow(&handle, resumed);  // 止まったまま、co_await せずに破棄する
    }
    CHECK(reported_exceptions.empty());
    handle.resume();  // 手放されたタスクは走り続け、終わるとフレームが自分を消す
    CHECK(*resumed);
    REQUIRE(reported_exceptions.size() == 1);
    CHECK(reported_exceptions[0].find("discarded") != std::string::npos);

    { auto finished = ThrowRuntimeError("finished"); }  // 終わったあとで破棄しても渡す
    CHECK(reported_exceptions.size() == 2);
    SDEngine::SetUnobservedExceptionHandler(previous);
}

TEST_CASE("SetUnobservedExceptionHandler returns the previous handler and nullptr restores the default")  // D-ENG-55
{
    const auto previous = SDEngine::SetUnobservedExceptionHandler(&RecordUnobservedException);
    CHECK(SDEngine::SetUnobservedExceptionHandler(nullptr) == &RecordUnobservedException);
    SDEngine::SetUnobservedExceptionHandler(previous);
}
```

- 既定の処理がログに書くことは、子プロセスのテスト（`ChildProcess.h`）で標準エラーの中身を確かめる。
- フレームが漏れないことは、Debug の CRT のリーク検出（`_CrtDumpMemoryLeaks`）をテストの exe の終わりで見るか、`promise_type` の生成と破棄の数をテストだけで数えて確かめる。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1、2. 値を返す、入れ子 | `TaskTests` の「nested co_await」 | doctest の結果（`Build/test-log.txt`） |
| 3. 例外が `co_await` した側に届く | `TaskTests` の「rethrown at co_await」 | 同上 |
| 4. `.Forget()` の例外とキャンセル | `TaskTests` の「replaced handler」 | 同上 |
| `bad_alloc` を保存しない（D-ENG-41） | `TaskTests` の「bad_alloc」 | 同上 |
| 待たずに破棄した `Task`、差し替えの形（D-ENG-55） | `TaskTests` の「destroyed without co_await」「previous handler」 | 同上 |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

### 実装で確かめること

- 呼んだ時点で動き出す形で、`unhandled_exception()` が `std::bad_alloc` を投げ直したとき、コルーチンのフレームが漏れずに破棄されるか（MSVC の動き）。
- 別のスレッドで終わる `Task` と、`co_await` で続きを登録する側が競合しても、続きが 1 回だけ再開されるか（`std::atomic` で状態を持つ）。FR-TASK-02 のテストで、ワーカーで終わる場合も確かめる。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- `co_await` せずに破棄した `Task` は走らせ続け、終わったときにフレームが自分を消す。結果は捨て、`OperationCanceledException` 以外の例外は「誰も受け取らなかった例外」の処理に渡す。`Task` は `[[nodiscard]]`（D-ENG-55）。
- `OperationCanceledException` は `std::exception` を継承し、`what()` は固定の文を返す（D-ENG-55）。
- 誰も受け取らなかった例外の処理の差し替えは `SetAssertionHandler` と同じ形（関数ポインタ、前の処理を返す、`nullptr` で既定、`std::atomic`）（D-ENG-55）。
