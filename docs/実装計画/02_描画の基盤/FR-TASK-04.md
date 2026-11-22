# FR-TASK-04 待ち合わせとキャンセル

| 項目 | 内容 |
|---|---|
| まとまり | [02 描画の基盤](../02_描画の基盤.md) |
| 仕様書 | [03_非同期処理](../../仕様書/基盤/03_非同期処理.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[03_非同期処理](../../仕様書/基盤/03_非同期処理.md) §2、§3）、決定記録（D-ENG-24、D-ENG-27、D-ENG-28、D-ENG-30、D-ENG-55）、[coding-style](../../rules/coding-style.md) から作った。FR-TASK-01〜03 の上に作る。

### 受け入れ条件（仕様書のまま）

単体テストが通る:

1. `WhenAll` がすべての結果を返す。
2. `WhenAny` が最初に終わったものを返す。
3. `TaskCompletionSource` で外から完了させられる。
4. `stop_token` で止めると `OperationCanceledException` が届く。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Core | `Core/TaskCompletionSource.h` | `SDEngine::TaskCompletionSource<T>` | 外から完了させる `Task<T>` を作る。`GetTask()`（1 回だけ。2 回目は `SDEngine::Check` で止める）。完了させる関数は `TrySetResult(value)`、`TrySetException(std::exception_ptr)`、`TrySetCanceled()` で、すでに完了していたら何もせずに `false` を返す（2 回目は正常に起こりうるので、失敗の `Result` やアサートにしない。D-ENG-55）。`TrySetCanceled()` は `OperationCanceledException` で完了させる。どのスレッドから完了させてもよい（状態は `std::atomic` と `std::mutex` で守る） |
| Core | `Core/Async.h/.cpp`（足す） | `SDEngine::Async::WhenAll(std::vector<Task<T>>)`、`WhenAll(Task<A>, Task<B>, ...)` | 受け取った `Task` を値で受けて持ち主になる（D-ENG-30）。同じ型の並びは `std::vector<T>` を並びの順で返し、型の違うタスクを並べる形は `std::tuple<A, B, ...>` を返す（D-ENG-55）。最初の例外ですぐに投げ直す（残りのタスクは走らせ続け、あとから出た例外は FR-TASK-01 の破棄した `Task` と同じく「誰も受け取らなかった例外」の処理へ渡す） |
| Core | `Core/Async.h/.cpp`（足す） | `SDEngine::Async::WhenAny(std::vector<Task<T>>)` | 勝った添字（`uint32_t`）と値の組（`WhenAnyResult<T>`）を返す。`Task<>` の並びは添字だけを返す（D-ENG-55）。負けたタスクは止めずに走らせ続け、あとから出た例外は `OperationCanceledException` を除いて「誰も受け取らなかった例外」の処理へ渡す。型の違うタスクを並べる `WhenAny` は作らない |
| Core | `Core/Async.h/.cpp`（足す） | 待つ関数のキャンセル | 待つ関数すべて（`WaitForTiming`、`NextFrame`、`DelayFrame`、`Delay`、`WaitUntil`、`WaitWhile`、`SwitchToMainThread`、`SwitchToThreadPool`）の最後の引数に `std::stop_token stop_token = {}` を足す（段階の引数のあと。D-ENG-55）。止められたことには、メインスレッドで段階を回すときに気づき、その時点で再開して `SDEngine::OperationCanceledException`（FR-TASK-01）を投げる（`std::stop_callback` で別のスレッドからすぐ起こさない。競合を作らないため）。`SwitchToThreadPool` は、ワーカーで再開したときに止められていれば投げる |
| Core | `Core/SyncWait.h/.cpp` | `SDEngine::SyncWait(Task<T>)` | コルーチンでない所から `Task` を待ち、結果を返すか例外を投げ直す。テストと起動時だけで使う（メインループの中で使わない）。メインスレッドで呼んだときは、待つあいだ `RunMainThreadQueue()`（切り替えの列だけ。FR-TASK-03）を回し、段階とフレームは進めない。段階を回している途中（`RunTiming()` の中）から呼ばれたら `SDEngine::Check` で止める（D-ENG-55） |

- `.Forget()` はキャンセルをログに書かない（FR-TASK-01）。

### 手順

1. `TaskCompletionSource<T>` のテストを書き、スタブで失敗を確かめてから作る（ほかのテストが、完了の順番を決めるのにこれを使う）。
2. `WhenAll`（並びと tuple の 2 つの形）を作る。最初の例外で投げ直すテストも通す。
3. `WhenAny` を作る。負けたタスクの例外が「誰も受け取らなかった例外」の処理に届くテストも通す。
4. 待つ関数に `std::stop_token` を足し、キャンセルのテストを通す。
5. `SyncWait` を作る。メインスレッドで呼び、`SwitchToMainThread()` を待つタスクが止まらずに終わることを確かめる。
6. `RunTests.bat` を Debug と Release で実行する。

### テストコード（`Tests/Runtime.Tests/Core/`）

```cpp
// Core/WhenAllTests.cpp
namespace
{
    SDEngine::TaskVoid ReceiveAll(std::vector<SDEngine::Task<int32_t>> tasks, std::shared_ptr<std::vector<int32_t>> out)
    {
        *out = co_await SDEngine::Async::WhenAll(std::move(tasks));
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
    // Task<int32_t> と Task<std::string> を WhenAll し、std::tuple<int32_t, std::string> が返る
}

TEST_CASE("WhenAll rethrows the first exception immediately")  // D-ENG-55
{
    // 3 つのうち 1 番目を TrySetException(runtime_error) で完了させた時点で、ほかが終わる前に co_await した側へ届く
}

TEST_CASE("WhenAny returns the task that finished first")  // 受け入れ条件 2
{
    // 3 つの TaskCompletionSource のうち 2 番目だけを完了させ、勝った添字が 1、値がその値になる。
    // そのあと負けた 1 番目を例外で完了させると、「誰も受け取らなかった例外」の処理に 1 回届く（D-ENG-55）
}

TEST_CASE("stopping through stop_token delivers OperationCanceledException")  // 受け入れ条件 4
{
    // DelayFrame(100, FrameTiming::Simulation, stop_token) を待つタスクを走らせ、stop_source.request_stop() のあとで
    // RunFrame を回すと、そのフレームの Simulation で、そのタスクの catch (const SDEngine::OperationCanceledException&) に届く
}

TEST_CASE("SyncWait returns the value of a Task that runs on a worker")
{
    SDEngine::TaskScheduler scheduler;
    CHECK(SDEngine::SyncWait(SDEngine::Async::RunOnThreadPool([] { return 5; })) == 5);
}

TEST_CASE("SyncWait on the main thread resumes SwitchToMainThread without advancing frames")  // D-ENG-55
{
    // ワーカーへ移ってから SwitchToMainThread() で戻って値を返すタスクを SyncWait し、値が返る。
    // GetFrameCount() は呼ぶ前と同じ
}
```

- ラムダのコルーチンはキャプチャしない（キャプチャはコルーチンのフレームに入らず、ラムダが先に消える）。引数は値で受ける。
- 段階の中から `SyncWait` を呼んだら止まること（`SDEngine::Check`）は、子プロセスのテスト（`ChildProcess.h`）で、異常終了とログの行を確かめる。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. `WhenAll` | `WhenAllTests` の「WhenAll」 | doctest の結果（`Build/test-log.txt`） |
| 2. `WhenAny` | `WhenAllTests` の「WhenAny」 | 同上 |
| 3. `TaskCompletionSource` | `WhenAllTests` の「TaskCompletionSource」 | 同上 |
| 4. `stop_token` で止める | `WhenAllTests` の「stop_token」 | 同上 |
| 待ち合わせの例外、tuple の形、`SyncWait`（D-ENG-55） | `WhenAllTests` の「tuple」「first exception」「SyncWait on the main thread」、子プロセスのテスト | 同上 |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

### 実装で確かめること

- ワーカーで `TrySetResult` したとき、待っている側がワーカーで再開すること（`co_await` のあとは元のスレッドに戻らない。D-ENG-28）と、そのあと `SwitchToMainThread()` で戻れること。
- `WhenAll` と `WhenAny` に空の並びを渡したときの動き。プログラムのバグとして `SDEngine::Check` で止める形で進める。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- `WhenAll` は同じ型の並びで `std::vector<T>`、型の違うものを並べる形で tuple を返す。`WhenAny` は勝った添字と値を返す（`Task<>` は添字だけ）（D-ENG-55）。
- `WhenAll` は最初の例外ですぐ投げ直す。`WhenAny` で負けたタスクは走らせ続け、その例外は「誰も受け取らなかった例外」の処理へ渡す（D-ENG-55）。
- `std::stop_token` は待つ関数すべての最後の引数で受け、止められたことにはメインスレッドで段階を回すときに気づく（D-ENG-55）。
- `TaskCompletionSource` は `TrySet` 系で、すでに完了していたら `false`（D-ENG-55）。
- メインスレッドで `SyncWait` を呼んだときは切り替えの列だけを回し、段階の中から呼ばれたら `SDEngine::Check` で止める（D-ENG-55）。
- スレッドプールのワーカーのスレッドから `SyncWait` を呼んだら `SDEngine::Check` で止める。止まることは、子プロセスのテスト（`ChildProcess.h`）で、異常終了とログの行を確かめる（D-ENG-67）。
