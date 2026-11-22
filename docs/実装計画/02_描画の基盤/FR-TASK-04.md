# FR-TASK-04 待ち合わせとキャンセル

| 項目 | 内容 |
|---|---|
| まとまり | [02 描画の基盤](../02_描画の基盤.md) |
| 仕様書 | [03_非同期処理](../../仕様書/基盤/03_非同期処理.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[03_非同期処理](../../仕様書/基盤/03_非同期処理.md) §2、§3）、決定記録（D-ENG-24、D-ENG-27、D-ENG-28、D-ENG-30）、[coding-style](../../rules/coding-style.md) から作った。FR-TASK-01〜03 の上に作る。

### 受け入れ条件（仕様書のまま）

単体テストが通る:

1. `WhenAll` がすべての結果を返す。
2. `WhenAny` が最初に終わったものを返す。
3. `TaskCompletionSource` で外から完了させられる。
4. `stop_token` で止めると `OperationCanceledException` が届く。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Core | `Core/TaskCompletionSource.h` | `SDEngine::TaskCompletionSource<T>` | 外から完了させる `Task<T>` を作る。`GetTask()`（1 回だけ。2 回目は `SDEngine::Check` で止める）、結果、例外、キャンセルで完了させる関数。どのスレッドから完了させてもよい（状態は `std::atomic` と `std::mutex` で守る）。2 回目の完了の扱いは「確認したいこと」の 4 |
| Core | `Core/Async.h/.cpp`（足す） | `SDEngine::Async::WhenAll()`、`WhenAny()` | 受け取った `Task` を値で受けて持ち主になる（D-ENG-30）。`Task` はムーブだけできるので、渡した側は使えなくなる。戻り値の形は「確認したいこと」の 1 |
| Core | `Core/Async.h/.cpp`（足す） | 待つ関数のキャンセル | `std::stop_token` を受け、止められたら、再開した時点で `SDEngine::OperationCanceledException`（FR-TASK-01）を投げる。どの関数が受けるか、いつ気づくかは「確認したいこと」の 3 |
| Core | `Core/SyncWait.h/.cpp` | `SDEngine::SyncWait(Task<T>)` | コルーチンでない所から `Task` を待ち、結果を返すか例外を投げ直す。テストと起動時だけで使う（メインループの中で使わない）。メインスレッドで呼んだときの扱いは「確認したいこと」の 5 |

- `.Forget()` はキャンセルをログに書かない（FR-TASK-01）。`WhenAll` や `WhenAny` の中の例外の扱いは「確認したいこと」の 2。

### 手順

1. `TaskCompletionSource<T>` のテストを書き、スタブで失敗を確かめてから作る（ほかのテストが、完了の順番を決めるのにこれを使う）。
2. `WhenAll` を作る。
3. `WhenAny` を作る。
4. 待つ関数に `std::stop_token` を足し、キャンセルのテストを通す。
5. `SyncWait` を作る。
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
    source.SetResult(7);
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
    sources[2].SetResult(30);  // 終わる順番を、並びの順番と変える
    sources[0].SetResult(10);
    CHECK(results->empty());
    sources[1].SetResult(20);
    CHECK(*results == std::vector<int32_t>{10, 20, 30});
}

TEST_CASE("WhenAny returns the task that finished first")  // 受け入れ条件 2
{
    // 3 つの TaskCompletionSource のうち 2 番目だけを完了させ、勝った添字が 1、値がその値になる
}

TEST_CASE("stopping through stop_token delivers OperationCanceledException")  // 受け入れ条件 4
{
    // DelayFrame(100, stop_token) を待つタスクを走らせ、stop_source.request_stop() のあとで RunFrame を回すと、
    // そのタスクの catch (const SDEngine::OperationCanceledException&) に届く
}

TEST_CASE("SyncWait returns the value of a Task that runs on a worker")
{
    SDEngine::TaskScheduler scheduler;
    CHECK(SDEngine::SyncWait(SDEngine::Async::RunOnThreadPool([] { return 5; })) == 5);
}
```

- ラムダのコルーチンはキャプチャしない（キャプチャはコルーチンのフレームに入らず、ラムダが先に消える）。引数は値で受ける。
- 完了させる関数の名前（`SetResult` か `TrySetResult` か）は、「確認したいこと」の 4 が決まってから直す。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. `WhenAll` | `WhenAllTests` の「WhenAll」 | doctest の結果（`Build/test-log.txt`） |
| 2. `WhenAny` | `WhenAllTests` の「WhenAny」 | 同上 |
| 3. `TaskCompletionSource` | `WhenAllTests` の「TaskCompletionSource」 | 同上 |
| 4. `stop_token` で止める | `WhenAllTests` の「stop_token」 | 同上 |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」 | `Build/test-results.txt` |

### 実装で確かめること

- ワーカーで `SetResult` したとき、待っている側がワーカーで再開すること（`co_await` のあとは元のスレッドに戻らない。D-ENG-28）と、そのあと `SwitchToMainThread()` で戻れること。
- `WhenAll` と `WhenAny` に空の並びを渡したときの動き。プログラムのバグとして `SDEngine::Check` で止める形で進める。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **`WhenAll` と `WhenAny` の引数と戻り値の形。**（おすすめ: UniTask に合わせて 2 つの形を持つ。同じ型の並び（`std::vector<Task<T>>`）は、`WhenAll` が `std::vector<T>`、`WhenAny` が勝った添字（`uint32_t`）と値の組。型の違うタスクを並べる形（`WhenAll(Task<A>, Task<B>)` が `std::tuple<A, B>`）は `WhenAll` だけ作る。`Task<>` の `WhenAny` は添字だけを返す）。
2. **待ち合わせの中の例外。**（おすすめ: `WhenAll` は最初の例外ですぐに投げ直す（UniTask と同じ）。`WhenAny` で負けたタスクは止めずに走らせ続け、あとから出た例外は、`OperationCanceledException` を除いて「誰も受け取らなかった例外」の処理（FR-TASK-01）に渡す）。
3. **キャンセルを受ける関数と、気づく時点。**（おすすめ: 待つ関数（`WaitForTiming`、`NextFrame`、`DelayFrame`、`Delay`、`WaitUntil`、`WaitWhile`、`SwitchToThreadPool`）の最後の引数に `std::stop_token stop_token = {}` を足す。止められたことには、メインスレッドで段階を回すときに気づき、その時点で再開して投げる（`std::stop_callback` で別のスレッドからすぐ起こすより、競合が無いため））。
4. **`TaskCompletionSource` を 2 回完了させたときの扱い。**（おすすめ: UniTask と同じく `TrySetResult`、`TrySetException`、`TrySetCanceled` にし、すでに完了していたら何もせずに `false` を返す。2 回目は正常に起こりうるので、失敗の `Result` やアサートにしない）。
5. **メインスレッドで `SyncWait` を呼んだときの扱い。** 待っているタスクが `SwitchToMainThread()` を待つと、そのままでは止まったままになる（おすすめ: `SyncWait` は待つあいだ、メインスレッドで呼ばれたときだけ、メインスレッドへの切り替えの続きを再開する。段階は進めない（フレームを進めない）。段階の中から呼ばれたら `SDEngine::Check` で止める）。
