# FR-TASK-03 フレームの段階と時間で待つ

| 項目 | 内容 |
|---|---|
| まとまり | [02 描画の基盤](../02_描画の基盤.md) |
| 仕様書 | [03_非同期処理](../../仕様書/基盤/03_非同期処理.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[03_非同期処理](../../仕様書/基盤/03_非同期処理.md) §2、§3）、決定記録（D-ENG-28、D-ENG-37、D-ENG-39）、D-ECS-06、[coding-style](../../rules/coding-style.md) から作った。FR-TASK-02 の `TaskScheduler` の上に作る。毎フレームのメインループにつなぐのは「システムの自己登録と毎フレーム実行」（FR-ECS-03）のときで、それまではテストからフレームと段階を進める（仕様書 §2 の注）。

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
| Core | `Core/TaskScheduler.h/.cpp`（足す） | `BeginFrame()`、`RunTiming(FrameTiming)`、`GetFrameCount()` | `BeginFrame()` でフレーム数を 1 つ進める。`RunTiming(timing)` は、その段階で再開する続きをまとめて再開する（指定した段階のシステムを実行する前に呼ぶ。システムは FR-ECS-03）。段階ごとに続きの列を持ち、`DelayFrame` の残りのフレーム数、`Delay` の期限、`WaitUntil` と `WaitWhile` の条件を、その段階を回すときに確かめる |
| Core | `Core/Async.h/.cpp`（足す） | `SDEngine::Async::WaitForTiming(timing)`、`NextFrame()`、`DelayFrame(n)`、`Delay(時間)`、`WaitUntil(条件)`、`WaitWhile(条件)` | どのスレッドから呼んでも、メインスレッドの段階で再開する。名前は `Yield` にしない（D-ENG-39）。条件は `requires std::predicate<Predicate&>` で受ける（D-ENG-29）。戻り値の型は「確認したいこと」の 3 |
| テスト | `Tests/Runtime.Tests/Common/TaskTestHelpers.h/.cpp`（足す） | `SDEngine::Tests::RunFrame(scheduler)` | `BeginFrame()` のあと、3 つの段階を順に `RunTiming()` する |

- 長く動くタスクの中で次のフレームを待つのはよい（D-ENG-37）。待つたびにヒープを確保しないよう、待ち受けの情報（残りのフレーム数、期限、条件）は待ち受けの型の中（コルーチンのフレームの中）に置き、段階の列には、その待ち受けへの参照をつなぐ（列は `clear()` で使い回す）。
- 条件（`WaitUntil`、`WaitWhile`）は、メインスレッドで、段階を回すときに評価する。

### 手順

1. `FrameTiming` と、`TaskScheduler` の `BeginFrame()`、`RunTiming()` を作る。FR-TASK-02 の `RunMainThreadQueue()` は、段階の列に置き換えるか、既定の段階の列として残す（「確認したいこと」の 1 が決まってから）。
2. 下のテストを書き、空のスタブで失敗を確かめる。
3. `WaitForTiming`、`NextFrame`、`DelayFrame` を作る。
4. `WaitUntil`、`WaitWhile`、`Delay` を作る。
5. `RunTests.bat` を Debug と Release で実行する。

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
    // Delay(50 ms) の前後で steady_clock を読み、フレームを回し続けて、再開までの時間が 50 ms 以上
}

TEST_CASE("WaitUntil resumes in the frame where the condition became true")  // 受け入れ条件 4
{
    // 条件の旗をフレーム 5 の前に立て、再開したフレームが 5 になる。WaitWhile は旗を下ろしたフレーム
}
```

- 再開したフレームの数え方（`DelayFrame` を呼んだフレームを 0 と数えるか）は、「確認したいこと」の 4 で決まってから期待値を直す。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. `DelayFrame(3)` | `FrameTimingTests` の「DelayFrame(3)」 | doctest の結果（`Build/test-log.txt`） |
| 2. `WaitForTiming` | `FrameTimingTests` の「WaitForTiming」 | 同上 |
| 3. `Delay` | `FrameTimingTests` の「Delay」 | 同上 |
| 4. `WaitUntil` | `FrameTimingTests` の「WaitUntil」 | 同上 |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

### 実装で確かめること

- 段階を回している途中で再開したタスクが、同じ段階の待ちをまた登録したとき、同じ `RunTiming()` の中で再開されず、次のその段階で再開されるか（無限ループにしない）。
- `Delay` のテストが、Debug でも Release でも安定して通るか（タイマの分解能）。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **既定の段階。** 段階を指定しない `NextFrame()`、`DelayFrame(n)`、`Delay()`、`WaitUntil()`、`WaitWhile()` と、ワーカーからの `SwitchToMainThread()` が、どの段階で再開するか。段階を引数で選べるようにするか（おすすめ: 既定は `Simulation`（UniTask の既定の `Update` にあたる）。UniTask と同じく、最後の引数で段階を選べるようにする）。
2. **`Delay` の時計。** 実時間か、フレームの時間（時間の倍率や一時停止を受けるもの）か。引数の型は何か（おすすめ: `std::chrono::steady_clock` の実時間。引数は `std::chrono::nanoseconds` で受け、`50ms` のようなリテラルを渡せるようにする。ゲームの時間の仕組みはまだ無いため）。
3. **`WaitForTiming`、`NextFrame` などの戻り値の型。** `Task<>` にするか、確保しない待ち受けの型にするか（おすすめ: 確保しない待ち受けの型。`Task<>` にすると、呼ぶたびにコルーチンのフレームを確保し、「長く動くタスクの中で次のフレームを待つのはよい」（D-ENG-37）と NFR-11 を守れない）。
4. **「次」の数え方。** `WaitForTiming(timing)` を、その段階をまだ回していないフレームで呼んだとき、同じフレームで再開するか。`DelayFrame(n)` は呼んだフレームから数えて n 回目の `BeginFrame()` のあとか（おすすめ: UniTask と同じ。`WaitForTiming` は同じフレームでまだ回していなければ同じフレーム、`NextFrame` と `DelayFrame` は必ず次のフレーム以降）。
5. **FR-ECS-03 より前に、Runtime.exe のメインループで段階を回すか。** 仕様書は「それまではテストから進める」と書くが、シェーダのホットリロード（FR-RHI-05）でコンパイルをワーカーで行うなら、Runtime.exe でもメインスレッドの続きを再開する必要がある（おすすめ: 非同期処理を Runtime.exe で使い始める要件のときに、メインループで 3 つの段階を順に回す。システムはまだ無いので、段階の続きの再開だけを行う）。
