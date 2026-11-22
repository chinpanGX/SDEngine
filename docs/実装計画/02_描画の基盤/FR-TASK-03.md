# FR-TASK-03 フレームの段階と時間で待つ

| 項目 | 内容 |
|---|---|
| まとまり | [02 描画の基盤](../02_描画の基盤.md) |
| 仕様書 | [03_非同期処理](../../仕様書/基盤/03_非同期処理.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[03_非同期処理](../../仕様書/基盤/03_非同期処理.md) §2、§3）、決定記録（D-ENG-28、D-ENG-37、D-ENG-39、D-ENG-55）、D-ECS-06、[coding-style](../../rules/coding-style.md) から作った。FR-TASK-02 の `TaskScheduler` の上に作る。この要件ではテストからフレームと段階を進める。Runtime.exe のメインループで 3 つの段階を回すのは、最初に非同期処理を使う要件「シェーダのホットリロードと PSO キャッシュ」（FR-RHI-05）のとき（D-ENG-55。仕様書 §2 の注の「FR-ECS-03 のとき」を置き換える）。段階の中でシステムを実行するのは FR-ECS-03。

### 受け入れ条件（仕様書のまま）

単体テストが通る。フレームと段階を進める処理をテストから呼び:

1. `DelayFrame(3)` がちょうど 3 フレーム後に再開する。
2. `WaitForTiming(timing)` が指定した段階で再開する。
3. `Delay` は指定した時間より前に再開しない。
4. `WaitUntil` は条件が真になったフレームで再開する。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Core | `Core/FrameTiming.h` | `SDEngine::FrameTiming` | `enum class`。`Initialization`、`Simulation`、`Presentation`（D-ECS-06） |
| Core | `Core/TaskScheduler.h/.cpp`（足す） | `BeginFrame()`、`RunTiming(FrameTiming)`、`GetFrameCount()`、`HasRunTiming(FrameTiming)` | `BeginFrame()` でフレーム数を 1 つ進め、段階を回した印を下ろす。`RunTiming(timing)` は、その段階で再開する続きをまとめて再開する（指定した段階のシステムを実行する前に呼ぶ。システムは FR-ECS-03）。段階ごとに「切り替えの列」（`SwitchToMainThread` の続き）と「待ちの列」を持ち、`DelayFrame` の残りのフレーム数、`Delay` の期限、`WaitUntil` と `WaitWhile` の条件を、その段階を回すときに確かめる |
| Core | `Core/TaskScheduler.h/.cpp`（変える） | `RunMainThreadQueue()` | FR-TASK-02 のものを、すべての段階の「切り替えの列」だけを回す関数にする（待ちの列とフレーム数は進めない）。`SyncWait`（FR-TASK-04）と `PumpMainThreadUntil` が使う |
| Core | `Core/Async.h/.cpp`（足す） | `SDEngine::Async::WaitForTiming(timing)`、`NextFrame(timing)`、`DelayFrame(n, timing)`、`Delay(std::chrono::nanoseconds, timing)`、`WaitUntil(条件, timing)`、`WaitWhile(条件, timing)` | どのスレッドから呼んでも、メインスレッドの段階で再開する。段階は最後の引数で選び、既定は `FrameTiming::Simulation`（D-ENG-55）。FR-TASK-04 で、そのあとに `std::stop_token` を足す。名前は `Yield` にしない（D-ENG-39）。条件は `requires std::predicate<Predicate&>` で受ける（D-ENG-29）。戻り値は `Task` ではなく、ヒープを確保しない待ち受けの型（`FrameAwaiter`、`DelayAwaiter`、`ConditionAwaiter`。D-ENG-37、D-ENG-55） |
| Core | `Core/Async.h/.cpp`（変える） | `SwitchToMainThread(timing)` | ワーカーから戻るときは、指定した段階（既定は `Simulation`）の切り替えの列に積む（D-ENG-55）。メインスレッドで呼んだらすぐ続ける（FR-TASK-02） |
| テスト | `Tests/Runtime.Tests/Common/TaskTestHelpers.h/.cpp`（足す） | `SDEngine::Tests::RunFrame(scheduler)` | `BeginFrame()` のあと、3 つの段階を順に `RunTiming()` する |

- 長く動くタスクの中で次のフレームを待つのはよい（D-ENG-37）。待つたびにヒープを確保しないよう、待ち受けの情報（残りのフレーム数、期限、条件）は待ち受けの型の中（コルーチンのフレームの中）に置き、段階の列には、その待ち受けへの参照をつなぐ（列は `clear()` で使い回す）。
- 条件（`WaitUntil`、`WaitWhile`）は、メインスレッドで、段階を回すときに評価する。
- `Delay` の時計は `std::chrono::steady_clock` の実時間（D-ENG-55）。時間の倍率や一時停止は受けない（ゲームの時間は FR-TIME-03 の仕組み）。
- 「次」の数え方は UniTask と同じ（D-ENG-55）。`WaitForTiming(timing)` は、今のフレームでその段階をまだ回していなければ同じフレームで、回したあとなら次のフレームで再開する。`NextFrame` と `DelayFrame(n)` は必ず次のフレーム以降で、`DelayFrame(n)` は呼んだフレームから数えて n 回目の `BeginFrame()` のあと、指定した段階で再開する。

### 手順

1. `FrameTiming` と、`TaskScheduler` の `BeginFrame()`、`RunTiming()` を作る。FR-TASK-02 の `RunMainThreadQueue()` を、段階ごとの切り替えの列を回す形に変える。
2. 下のテストを書き、空のスタブで失敗を確かめる。
3. `WaitForTiming`、`NextFrame`、`DelayFrame` を作る。
4. `WaitUntil`、`WaitWhile`、`Delay` を作る。
5. 既定の段階と、ワーカーからの `SwitchToMainThread()` が `Simulation` で再開するテストを通す。
6. `RunTests.bat` を Debug と Release で実行する。

### テストコード（`Tests/Runtime.Tests/Core/`）

```cpp
// Core/FrameTimingTests.cpp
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
}

TEST_CASE("DelayFrame(3) resumes exactly three frames later")  // 受け入れ条件 1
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

TEST_CASE("WaitForTiming resumes in the requested timing")  // 受け入れ条件 2
{
    SDEngine::TaskScheduler scheduler;
    auto done = std::make_shared<bool>(false);
    WaitTiming(SDEngine::FrameTiming::Presentation, done).Forget();

    scheduler.BeginFrame();
    scheduler.RunTiming(SDEngine::FrameTiming::Initialization);
    CHECK_FALSE(*done);
    scheduler.RunTiming(SDEngine::FrameTiming::Simulation);
    CHECK_FALSE(*done);
    scheduler.RunTiming(SDEngine::FrameTiming::Presentation);
    CHECK(*done);
    // Initialization と Simulation についても同じ形で確かめる
}

TEST_CASE("Delay does not resume before the requested time")  // 受け入れ条件 3
{
    // Delay(50ms) の前後で steady_clock を読み、フレームを回し続けて、再開までの時間が 50 ms 以上
}

TEST_CASE("WaitUntil resumes in the frame where the condition became true")  // 受け入れ条件 4
{
    // 条件の旗をフレーム 5 の前に立て、再開したフレームが 5 になる。WaitWhile は旗を下ろしたフレーム
}

TEST_CASE("WaitForTiming resumes in the same frame if the timing has not run yet")  // D-ENG-55
{
    // BeginFrame と Initialization を回したあとで WaitForTiming(Simulation) を呼ぶと、同じフレームの Simulation で再開する。
    // Simulation を回したあとで呼ぶと、次のフレームの Simulation で再開する。NextFrame() は同じフレームでは再開しない
}

TEST_CASE("the default timing is Simulation, also for SwitchToMainThread from a worker")  // D-ENG-55
{
    // NextFrame() と、ワーカーから SwitchToMainThread() した続きが、Initialization では再開せず、Simulation で再開する
}

static_assert(!std::is_same_v<decltype(SDEngine::Async::NextFrame()), SDEngine::Task<>>);  // 確保しない待ち受けの型（D-ENG-55）
```

- `DelayFrame(3)` の期待値（`start + 3`）は、上の「次」の数え方（呼んだフレームから数えて 3 回目の `BeginFrame()` のあと）で決まる。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. `DelayFrame(3)` | `FrameTimingTests` の「DelayFrame(3)」 | doctest の結果（`Build/test-log.txt`） |
| 2. `WaitForTiming` | `FrameTimingTests` の「WaitForTiming」 | 同上 |
| 3. `Delay` | `FrameTimingTests` の「Delay」 | 同上 |
| 4. `WaitUntil` | `FrameTimingTests` の「WaitUntil」 | 同上 |
| 「次」の数え方、既定の段階（D-ENG-55） | `FrameTimingTests` の「same frame」「default timing」 | 同上 |
| 待つたびに確保しない（D-ENG-37） | `static_assert` の型の確かめと、レビューで待ち受けの型にヒープ確保が無いこと | doctest のビルド、レビューの記録 |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

### 実装で確かめること

- 段階を回している途中で再開したタスクが、同じ段階の待ちをまた登録したとき、同じ `RunTiming()` の中で再開されず、次のその段階で再開されるか（無限ループにしない）。
- `Delay` のテストが、Debug でも Release でも安定して通るか（タイマの分解能）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- 既定の段階は `Simulation`。待つ関数とワーカーからの `SwitchToMainThread()` は、最後の引数で段階を選べる（D-ENG-55）。
- `Delay` は `std::chrono::steady_clock` の実時間で、引数は `std::chrono::nanoseconds`（D-ENG-55）。
- `WaitForTiming`、`NextFrame`、`DelayFrame` などは、`Task` ではなく確保しない待ち受けの型を返す（D-ENG-37、D-ENG-55）。
- 「次」の数え方は UniTask と同じ（D-ENG-55）。
- Runtime.exe のメインループで 3 つの段階を回すのは FR-RHI-05 のとき（D-ENG-55）。この要件ではテストから回す。
