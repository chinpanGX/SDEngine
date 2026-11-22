# FR-EDT-12 ログとシェーダエラーの Console 表示

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md) §2）、[27_Console](../../仕様書/エディタ/27_Console.md) §2 の関連の注、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節（メッセージの形式。`LogBatch` は `level`、`time`、`category`、`message`、任意で `file`、`line`、シェーダのエラーは `category = Shader` と `asset`。10 Hz まで、1 回に 256 件まで、多すぎるときは古いものを捨てて「N 件省略」を入れる）、D-ENG-52（ランタイム側は `Runtime/EditorLink/`）、[coding-style](../../rules/coding-style.md) から作った。

FR-RHI-01 の `Core/Log`（LogInfo / LogWarning / LogError）を広げる。メッセージの型と送受信の経路は FR-EDT-03（EditorLink の `SendLogBatch`、`RuntimeEventRouter`）、接続の順序（`HelloAck`）は FR-EDT-13 のもの（どちらも表で前にある）。Console の一覧の画面は「Console のログ一覧」（FR-CON-01。表ですぐ後）で、この要件は `LogStore` とステータスバーへ届けるところまでを作る。`ConsoleViewModel` を `LogStore` につなぐのは FR-CON-01。

### 受け入れ条件（仕様書のまま）

1. ログの転送を単体テストで確かめる。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Core | `Core/Log.h/.cpp`（変える） | `SDEngine::LogEntry`、`LogLevel`、`AddLogSink()`、`RemoveLogSink()` | ログの 1 件（種類、時刻、カテゴリ、本文、任意でファイル、行、アセット）。書いたログを、標準出力とデバッガの出力に加えて、登録した受け手にも渡す。どのスレッドから書いてもよい（`std::mutex`） |
| Core | `Core/Log.h`（変える） | `LogInfo(category, message)`、`LogWarning(category, message)`、`LogError(category, message)` | カテゴリは文字列で受ける。カテゴリを渡さない今の関数は `"General"` にする |
| EditorLink | `Runtime/EditorLink/LogForwarder.h/.cpp` | `SDEngine::EditorLink::LogForwarder` | `AddLogSink` で受けたログを、上限 256 件の並びにためる。あふれたら古いものを捨てて数える。`TakeBatch(now)` は前回から 100 ms 以上たっていれば、たまった分（最大 256 件）と「N 件省略」の 1 件を返す。時刻を引数で受け、テストで進められるようにする。`HelloAck` の前は送らずにため続け（同じ 256 件の上限）、`HelloAck` のあとの最初の `TakeBatch` で送る |
| EditorLink | `Runtime/EditorLink/EditorSession.cpp`（FR-EDT-03 で作った所。足す） | `EditorSession::PumpLogs(now)` | メインスレッドのフレームの先頭（受信の処理のあと）で `LogForwarder::TakeBatch(now)` を呼び、空でなければ `SendLogBatch` で送る（送信はキューに積むだけで、実際に送るのは FR-EDT-01 のネットワークスレッド）。実装済みの `TcpConnection` には処理を差し込む口が無いので、ネットワークスレッドは変えない |
| RenderHardwareInterface | `RenderHardwareInterface/ShaderCompiler.cpp`（変える） | — | コンパイルエラーを `category = "Shader"` とシェーダのファイルを `asset` に入れて書く（FR-RHI-05 のエラーの出し方を広げる） |
| Editor.Core | `Logging/LogEntry.cs` | `SDEngine.Editor.Core.Logging.LogEntry`、`LogLevel` | `LogBatch` の 1 件と同じ項目。Console（FR-CON-01 の `ConsoleViewModel.Add`）が受ける型 |
| Editor.Core | `Logging/LogStore.cs` | `LogStore` | `LogBatch` を受けて順に足し、`EntryAdded` と `Latest` を出す。エディタ自身の警告（レイアウトが読めない（FR-EDT-04）、digest のずれ（FR-EDT-14）など）も `AddEditorEntry` で同じ所に入れる。件数の上限は置かない（FR-CON-01 と同じ扱い） |
| Editor.Core | `Logging/LogBatchHandler.cs` | `LogBatchHandler` | `RuntimeEventRouter` の `LogBatch` の受け手。`LogStore` に足す |
| Editor | `App.xaml.cs`（変える） | — | `LogStore.Latest` が変わったら FR-EDT-05 の `StatusBarViewModel.SetLatestLog` を呼ぶ。FR-EDT-04 の `LayoutPersistence` の警告の受け手を `LogStore.AddEditorEntry` にする |

- ログの受け手（`AddLogSink`）はどのスレッドからも呼ばれ、`LogForwarder` の並びに積むだけにする（`std::mutex`）。取り出して送るのはメインスレッドだけ。メインスレッドが長く止まっているあいだのログは、並び（256 件）にたまり、あふれた分は「N 件省略」になる。ログの受け手の中では例外を投げない（どのスレッドからも呼ばれるため）。
- 定常状態でログが出ないあいだは、`TakeBatch` は確保しない（D-ENG-37。並びはメンバに持って `reserve` する）。

### 手順

1. `Core/Log` に `LogEntry`、カテゴリ付きの関数、受け手の登録を足す。テストを先に書く（下の 1、5）。
2. `LogForwarder` を作る（下の 2〜4、6）。
3. `EditorSession::PumpLogs` をメインループのフレームの先頭から呼んで送る。シェーダのエラーの書き方を変える。
4. `LogEntry`、`LogStore`、`LogBatchHandler` を作る（下の 7、8）。
5. ステータスバーと FR-EDT-04 の警告を `LogStore` につなぐ。
6. `Tests\RunTests.bat` を Debug と Release で通す。

### テストコード

```cpp
// Tests/Runtime.Tests/Core/LogSinkTests.cpp
TEST_CASE("a registered sink receives entries written from another thread")  // 1
{
    std::vector<SDEngine::LogEntry> received;
    std::mutex mutex;
    const auto handle = SDEngine::AddLogSink([&](const SDEngine::LogEntry& entry) {
        const std::scoped_lock lock(mutex);
        received.push_back(entry);
    });
    {
        auto thread = SDEngine::StartThread("LogTest", [](std::stop_token) { SDEngine::LogWarning("from worker"); });
    }
    SDEngine::RemoveLogSink(handle);
    REQUIRE(received.size() == 1);
    CHECK(received[0].level == SDEngine::LogLevel::Warning);
    CHECK(received[0].message == "from worker");
    CHECK(received[0].category == "General");                // 5. カテゴリを渡さないときの既定
}

// Tests/Runtime.Tests/EditorLink/LogForwarderTests.cpp
TEST_CASE("batches are sent at most every 100 ms")  // 2
{
    SDEngine::EditorLink::LogForwarder forwarder;
    forwarder.MarkConnected();
    const auto t0 = std::chrono::steady_clock::time_point{};
    forwarder.Push(Entry("a"));
    CHECK(forwarder.TakeBatch(t0).entries.size() == 1);
    forwarder.Push(Entry("b"));
    CHECK(forwarder.TakeBatch(t0 + std::chrono::milliseconds(50)).entries.empty());
    CHECK(forwarder.TakeBatch(t0 + std::chrono::milliseconds(100)).entries.size() == 1);
}

TEST_CASE("overflow keeps the newest 256 and reports the dropped count")  // 3
{
    SDEngine::EditorLink::LogForwarder forwarder;
    forwarder.MarkConnected();
    for (uint32_t i = 0; i < 300; ++i) { forwarder.Push(Entry(std::to_string(i))); }
    const auto batch = forwarder.TakeBatch({});
    CHECK(batch.entries.front().message == "44");     // 0〜43 の 44 件が捨てられた
    CHECK(batch.dropped_count == 44);                 // 「44 件省略」の 1 件として送る
}

TEST_CASE("shader errors keep the Shader category and the asset path")  // 4
{
    // ShaderCompiler のエラー → LogForwarder → LogBatch の JSON に category = "Shader" と asset がある
}

TEST_CASE("entries written before HelloAck are held and sent after it")  // 6
{
    SDEngine::EditorLink::LogForwarder forwarder;
    forwarder.Push(Entry("boot"));
    CHECK(forwarder.TakeBatch({}).entries.empty());   // まだつながっていない
    forwarder.MarkConnected();                        // HelloAck を受けた
    CHECK(forwarder.TakeBatch({}).entries.front().message == "boot");
}
```

```csharp
// Tests/Editor.Tests/Logging/LogStoreTests.cs
[Fact]
public void LogBatchEntriesAreAddedInOrderAndLatestIsTheLast()  // 7
{
    var store = new LogStore();
    new LogBatchHandler(store).Handle(TestMessages.LogBatch(("Info", "a"), ("Warning", "b")));
    Assert.Equal(["a", "b"], store.Entries.Select(entry => entry.Message));
    Assert.Equal("b", store.Latest!.Message);
}

[Fact]
public void ShaderErrorKeepsCategoryAndAsset() { /* category = Shader、asset = "Shaders/Lit.hlsl" のまま入る */ }  // 8
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. ログの転送の単体テスト | `LogSinkTests`、`LogForwarderTests`（C++）、`LogStoreTests`（C#） | `Build/test-log.txt` の doctest と xUnit の結果 |
| （規約）自分のコードの警告 0 | `RunTests.bat` の「L0 C++ compiler warnings」と C# のビルド | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。
- ランタイムとつないで起動し、起動ログ（Agility SDK の版。FR-RHI-01）がステータスバーに出ることは、スクリーンショットを証拠に残す（L3 の代わりにはしない）。Console の一覧に出ることは FR-CON-01 で確かめる。

### 実装で確かめること

- ログの受け手の中で、さらにログを書いたとき（受け手の中の失敗）に、ロックが二重にかからないこと。
- `LogStore` に上限を置かないで、長く動かしたときのメモリの増え方。問題になったら測った値を添えて報告する。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. カテゴリは文字列で持ち、`LogError(category, message)` の形を足す。カテゴリを渡さない今の関数は `"General"` にする。
2. エディタにつなぐ前（`HelloAck` の前）のログは、同じ上限（256 件）でためておき、`HelloAck` のあとに送る。
3. エディタ側で持つログの上限は、FR-CON-01 と同じ扱いにする（`LogStore` と Console の一覧で同じ）。FR-CON-01 の案に合わせ、上限は置かない。

### 決めたこと（2026-11-23。食い違いの直し。D-PH-15）

1. ログを送るのは、ネットワークスレッドではなく、メインスレッドのフレームの先頭（`EditorSession::PumpLogs`）にする。実装済みの `TcpConnection`（FR-EDT-01）には、ネットワークスレッドに処理を差し込む口が無く、作り直さずに済むため。10 Hz の間引きと 256 件の上限はそのまま。メインスレッドが止まっているあいだのログは、止まりが解けたあとに送る。
