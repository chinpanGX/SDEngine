# FR-TASK-02 スレッドプールとスレッドの切り替え

| 項目 | 内容 |
|---|---|
| まとまり | [02 描画の基盤](../02_描画の基盤.md) |
| 仕様書 | [03_非同期処理](../../仕様書/基盤/03_非同期処理.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[03_非同期処理](../../仕様書/基盤/03_非同期処理.md) §2、§3）、決定記録（D-ENG-27、D-ENG-28、D-ENG-37、D-ENG-38、D-ENG-55）、[coding-style](../../rules/coding-style.md) から作った。FR-TASK-01 の `Task` と `TaskVoid` の上に作る。Runtime.exe で `TaskScheduler` を作ってメインループで回すのは、シェーダのホットリロード（FR-RHI-05）のとき（D-ENG-55）。この要件ではテストからだけ使う。

### 受け入れ条件（仕様書のまま）

単体テストが通る:

1. 切り替えのあとのスレッド ID がワーカーのもの、メインスレッドのものになる。
2. ワーカーの数が上の式のとおりになる（コア数から 3（メイン、ネットワーク、ウィンドウ）を引いた数で、最低 1）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Core | `Core/ThreadPool.h/.cpp` | `SDEngine::ThreadPool` | ワーカーを `SDEngine::StartThread()` で作る（D-ENG-38。名前は `"Worker 0"` のように番号を付ける）。仕事の列は全ワーカーで共有する 1 本（`std::mutex` と `std::condition_variable_any`、停止は `std::stop_token`。D-ENG-27）。列に積むのは再開するコルーチンのハンドル（`std::coroutine_handle<>`）。`GetWorkerCount()`、`IsWorkerThread(std::thread::id)` |
| Core | `Core/ThreadPool.h` | `SDEngine::Detail::CalculateWorkerCount(uint32_t core_count)` | `max(1, core_count - 3)`。テストで式そのものを確かめるため、コア数を引数で受ける。0 や 3 以下でも 1 を返す（符号なしの引き算で桁あふれさせない） |
| Core | `Core/ThreadPool.h/.cpp` | `SDEngine::Detail::GetCoreCount()` | 「コア数」は論理プロセッサの数（D-ENG-55）。`std::thread::hardware_concurrency()` を返し、0 が返ったら 1 を返す |
| Core | `Core/TaskScheduler.h/.cpp` | `SDEngine::TaskScheduler` | RAII のオブジェクト（D-ENG-55）。作ったスレッドをメインスレッドとし、ワーカー `CalculateWorkerCount(GetCoreCount())` 本のスレッドプールと、メインスレッドで再開する続きの列を持つ。作ると「今のスケジューラ」になり、`Async` の関数はそれを使う。同時に 2 つ作ったら `SDEngine::Check` で止める。破棄で、ワーカーに停止を伝えて終わるまで待ち、列に残った続きは再開せずに破棄する。その続きを `co_await` で待っているコルーチンのフレームも、つながりをたどって再開せずに破棄する（漏れも二重の破棄も無くす。D-ENG-64）。続きが実行中の `Task<T>` で、持ち主の `Task` のオブジェクトがまだ生きているときは、フレームを破棄せず、`OperationCanceledException` を入れて終わった状態にし、後始末は持ち主に任せる（持ち主の破棄か `co_await` のときに片付ける。D-ENG-65）。`RunMainThreadQueue()` で `SwitchToMainThread()` の続きをメインスレッドで再開する。`IsMainThread()`。FR-TASK-03 で段階ごとの列に広げる |
| Core | `Core/Async.h/.cpp` | `SDEngine::Async::SwitchToThreadPool()`、`SwitchToMainThread()`、`RunOnThreadPool(function)` | 切り替えは待ち受けの型（`await_suspend` で列に積む）を返す。すでにメインスレッドにいるときの `SwitchToMainThread()` は `await_ready()` が真で、すぐ続ける。`SwitchToThreadPool()` はワーカーで呼んでも常に列に積む（D-ENG-55）。`RunOnThreadPool` はワーカーへ移ってから `function` を呼び、戻り値を `Task<R>` で返す（`function` は値で受ける。D-ENG-30）。`co_await` のあとは元のスレッドに戻らない。ワーカーから戻るときに再開する段階は FR-TASK-03（既定は `Simulation`） |
| テスト | `Tests/Runtime.Tests/Common/TaskTestHelpers.h/.cpp` | `SDEngine::Tests::PumpMainThreadUntil(scheduler, condition)` | 条件が真になるまでメインスレッドの列を回す。5 秒で終わらなければ失敗にする（テスト全体が止まらないように） |

- ワーカーでは RenderHardwareInterface と ECS に触らない（D-ENG-09）。`SwitchToMainThread()` で戻ってから触る。
- テストは `TEST_CASE` ごとに `TaskScheduler` を作る（テストの exe の `main` では作らない。2 つ同時に作らないため）。Runtime.exe の `main` で作るのは FR-RHI-05（D-ENG-55）。
- メインスレッドの列は、2 本の `std::vector` を入れ替えて使い回し、`clear()` で空にする（毎フレーム回すので、定常状態で確保しない。D-ENG-37）。

### 手順

1. `CalculateWorkerCount` と `GetCoreCount` のテストを書き、スタブで失敗を確かめてから作る。
2. `ThreadPool` を作る（仕事の列と、`StartThread` で作るワーカー）。
3. `TaskScheduler` と `Async::SwitchToThreadPool()`、`SwitchToMainThread()` を作り、切り替えのテストを通す。
4. `RunOnThreadPool()` を作る。
5. FR-TASK-01 の「実装で確かめること」の 2（ワーカーで終わる `Task` を `co_await` する）をテストに足す。
6. `RunTests.bat` を Debug と Release で実行する。

### テストコード（`Tests/Runtime.Tests/Core/`）

```cpp
// Core/ThreadPoolTests.cpp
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
    // RunOnThreadPool の中でスレッド ID を返し、IsWorkerThread が真になることを確かめる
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
    // ワーカーへ移ったあと SwitchToMainThread を待つタスクを走らせ、列を回さずに scheduler を破棄する。
    // 破棄が戻り（ワーカーが止まって終わっている）、続きは再開されない（旗が立たない）
}
```

- ラムダのコルーチンはキャプチャしない（キャプチャはコルーチンのフレームに入らない）。引数は値で受ける。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 切り替えのあとのスレッド ID | `ThreadPoolTests` の「SwitchToThreadPool ... comes back」 | doctest の結果（`Build/test-log.txt`） |
| 2. ワーカーの数 | `ThreadPoolTests` の「worker count」 | 同上 |
| 切り替えの扱いと寿命（D-ENG-55） | `ThreadPoolTests` の「continues immediately」「destroying TaskScheduler」 | 同上 |
| スレッドの作り方（D-ENG-38） | コードに `std::jthread` と `std::thread` を直接作る所が無いことを、レビューで確かめる | レビューの記録 |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

### 実装で確かめること

- `TaskScheduler` を破棄したとき、列に残ったコルーチンのハンドルを `destroy()` してよいか（ほかに持ち主がいないか）。漏れと二重の破棄が無いことを、Debug の CRT のリーク検出で確かめる。
- 切り替えのテストを 1000 回繰り返しても、取りこぼし（再開されない続き）や二重の再開が起きないか（Debug と Release）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- 「コア数」は論理プロセッサの数。`std::thread::hardware_concurrency()` で取り、0 なら 1（D-ENG-55）。
- スレッドプールとメインスレッドの列は、`main` で作る RAII の `TaskScheduler` が持ち、作ったスレッドがメインスレッド。`Async` の関数は今のスケジューラを使い、破棄でワーカーを止めて待ち、残った続きは再開せずに破棄する（D-ENG-55）。Runtime.exe で作るのは FR-RHI-05。
- すでにメインスレッドにいるときの `SwitchToMainThread()` はすぐ続け、`SwitchToThreadPool()` は常に列に積む（D-ENG-55）。ワーカーから戻るときの段階は FR-TASK-03 で、既定は `Simulation`。
