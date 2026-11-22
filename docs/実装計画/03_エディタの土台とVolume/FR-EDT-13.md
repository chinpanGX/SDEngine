# FR-EDT-13 ランタイム接続の管理と状態表示

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) §2）、3.2 節の Q-EDT-13、3.3 節の U-03-6、3.4 節「起動（N-21-08、X-03、X-07）」「統合テストの置き場（X-04）」、§4 の S-15 とステータスバー、[40_検証](../../仕様書/品質/40_検証.md) §3.6（UI 自動化）、[csharp-editor](../../rules/csharp-editor.md)、規約から作った。FR-EDT-01 の通信の上に作る。

### 受け入れ条件（仕様書のまま）

1. 接続状態の ViewModel テスト（機械判定）。
2. 統合テストで、`--null-render` のランタイムを起動し、接続状態が Connecting → Connected になる。Connected までの時間は暫定値（案）10 秒以内で進め、測った値を記録し、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)）。
3. UI 自動化（FlaUI）で、ステータスバーの文字が Connecting → Connected の順に変わる。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Connection/RuntimeConnectionManager.cs` | `RuntimeConnectionManager`、`ConnectionState` | 起動の順序（N-21-08）: 127.0.0.1 の port 0 で待ち受け → OS が割り当てたポート、乱数の `session` トークン（128bit）、自分の PID を引数にしてランタイムを起動 → `Hello` → `HelloAck` → `InitProgress` → `RuntimeReady` → `AssetTableSet` → `ViewAttach` → 全体送り。状態は Connecting / Connected / Stopped。タイムアウトの暫定値（案）: 起動から接続まで 10 秒、初期化の進捗が 15 秒止まったら失敗・全体 120 秒。時計は `TimeProvider` で差し替えられるようにする |
| Editor.Core | `Connection/RuntimeProcessLauncher.cs` | `RuntimeProcessLauncher`、`IRuntimeProcess` | `Runtime.exe --editor 127.0.0.1:<port> --session <token> --editor-pid <pid>` を起動し、ジョブオブジェクトに入れる（N-21-08）。テストでは偽の実装に替える |
| Editor.Core | `Connection/ConnectionStatusViewModel.cs` | `ConnectionStatusViewModel` | ステータスバーの中央の文字（`Runtime: Connecting` など。S-15）と状態 |
| Editor | `MainWindow.xaml`（変える） | ステータスバーの接続状態の要素 | `AutomationId` を付け、UI 自動化から読めるようにする（ステータスバーの全体は「確認したいこと」の 2） |
| Editor | `App.xaml.cs`（変える） | — | 起動時に `RuntimeConnectionManager` を始め、`SynchronizationContext` を渡す。開発用の入口 `--port <固定> --no-spawn`（X-03、D-ENV-03）を受ける |
| Runtime.exe | `main.cpp`、`EditorLink.cpp`（変える） | `--null-render`、`--session`、`--editor-pid`、`--connect-retry`、`--no-exit-on-disconnect` | D3D12 の初期化の前に接続し（失敗したら再試行）、`Hello` を送る。`InitProgress` のあと `RuntimeReady`。`--null-render` は GPU に描かない（D3D12 のデバイスもウィンドウも作らない。統合テスト用。21 §2 の冒頭） |
| テスト | 統合テストと UI 自動化のプロジェクト（置き場所は「確認したいこと」の 3） | `ConnectionIntegrationTests`、`StatusBarUiTests` | 実際の Runtime.exe と Editor.exe を起動する xUnit のテスト（L2。X-04、U-03-6） |

- FlaUI（UIA3。MIT）は決まった道具（U-03-6、[40_検証](../../仕様書/品質/40_検証.md) §3.6）。NuGet で足し、[libraries](../../rules/libraries.md) の表と `Directory.Packages.props` に書く。
- 対話のデスクトップが無いとき、UI 自動化と統合テストは理由付きの SKIP にする（40_検証 §3.2）。
- 起動の順序のうち、`AssetTableSet` はアセットの GUID の表（FR-PRJ-05）、`ViewAttach` は Scene View（FR-SV-01）、全体送りは FR-EDT-14 ができたときに足す。この要件では、その手前（`RuntimeReady`）までを通す。

### 手順

1. `RuntimeConnectionManager` と `ConnectionStatusViewModel` を、偽のランタイム（メモリ上の対と偽の `IRuntimeProcess`）で作る。状態の移り変わりとタイムアウトのテストを先に書く（下の 1）。
2. Runtime.exe に引数と `--null-render` を足し、`Hello`、`InitProgress`、`RuntimeReady` を送る。
3. `RuntimeProcessLauncher` を作る（ジョブオブジェクトの登録を含む）。
4. 統合テストのプロジェクトを作り、`RunTests.bat` に足す。`--null-render` のランタイムで Connecting → Connected と、かかった時間を記録するテストを書く（下の 2）。
5. FlaUI を足し、Editor.exe のステータスバーの文字を読むテストを書く（下の 3）。
6. 測った時間を、最後の人の確認のための記録に残す（[実装で確定すること](../../仕様書/実装で確定すること.md)）。

### テストコード

```csharp
// Tests/Editor.Tests/Connection/RuntimeConnectionManagerTests.cs（受け入れ条件 1）
[Fact]
public void State_GoesConnectingThenConnected_WhenHandshakeAndReadyArrive()
{
    var time = new TestTimeProvider();                 // TimeProvider を継承したテストの時計（NuGet を足さない）
    var runtime = new FakeRuntime();                       // メモリ上の対と偽のプロセス
    var manager = new RuntimeConnectionManager(runtime.Launcher, runtime.Listener, time);
    var status = new ConnectionStatusViewModel(manager);

    manager.Start();
    Assert.Equal("Runtime: Connecting", status.Text);
    runtime.SendHello(matchingHashes: true);
    runtime.SendRuntimeReady();
    runtime.CompleteInitialSync();
    Assert.Equal("Runtime: Connected", status.Text);
}

[Fact]
public void State_BecomesStopped_WhenNoConnectionWithinTenSeconds()
{
    // TestTimeProvider を 10 秒進めると Stopped になり、理由を持つ
}

[Fact]
public void InitTimeout_IsExtendedByInitProgress() { /* 進捗が来るたびに 15 秒が延びる。全体は 120 秒 */ }
```

```csharp
// 統合テスト ConnectionIntegrationTests.cs（受け入れ条件 2）
[Fact]
public async Task NullRenderRuntime_ReachesConnected_AndRecordsTheTime()
{
    var states = new List<ConnectionState>();
    using var manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, "--null-render");
    manager.StateChanged += states.Add;
    var stopwatch = Stopwatch.StartNew();
    manager.Start();
    await manager.WaitForStateAsync(ConnectionState.Connected, TimeSpan.FromSeconds(10));  // 暫定値（案）
    TestLog.Record("FR-EDT-13 Connected までの時間", stopwatch.Elapsed);
    Assert.Equal([ConnectionState.Connecting, ConnectionState.Connected], states);
}

// UI 自動化 StatusBarUiTests.cs（受け入れ条件 3）
[Fact]
public void StatusBar_ShowsConnectingThenConnected()
{
    using var app = EditorApp.Launch();                                 // FlaUI で Editor.exe を起動
    var texts = app.ObserveText("RuntimeConnectionStatus", until: "Runtime: Connected", TimeSpan.FromSeconds(10));
    Assert.Equal(["Runtime: Connecting", "Runtime: Connected"], texts.Distinct());
}
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 接続状態の ViewModel テスト | `RuntimeConnectionManagerTests` | xUnit の結果（`Build/test-log.txt`） |
| 2. 統合テストで Connecting → Connected（10 秒以内） | `ConnectionIntegrationTests`（`--null-render`） | `Build/test-results.txt` の L2 の行と、`Build/test-log.txt` の測った時間 |
| 3. UI 自動化でステータスバーが Connecting → Connected | `StatusBarUiTests` | `Build/test-results.txt` の UI 自動化の行 |
| （規約）警告 0 | `RunTests.bat` の L0 | `Build/test-results.txt` |

### 実装で確かめること

- ジョブオブジェクトの登録の動作（21 3.4 節「ハングと孤児」の最後: 実装の最初に確かめる。[実装で確定すること](../../仕様書/実装で確定すること.md) §2）。
- FlaUI で読むステータスバーの文字の変わり目を取りこぼさない読み方（文字の変更のイベントを使うか、短い間隔で読むか）。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **Connected にする時点。** 仕様書の起動の順序は全体送りまでを並べるが、どこで Connected にするかは書いていない。おすすめ: 全体送りの `SyncApplied` を受けたとき（notes C §9.1）。全体送り（FR-EDT-14）ができるまでは `RuntimeReady` を受けたときにし、FR-EDT-14 で移す。
2. **ステータスバーを、この要件で作るか。** ステータスバーの全体は FR-EDT-05 で、まとまりの表ではこの要件より後にある。おすすめ: この要件で、ステータスバーの枠と接続状態の要素だけを `MainWindow.xaml` に置き、FR-EDT-05 で左（ログ）と右（GPU / CPU 時間）を足す。
3. **統合テストの置き場所。** 40_検証 §3.6 は UI 自動化を `Tests/Editor.UiTests/` に置くと決め、統合テストは「L2 に含める」とだけ書く。おすすめ: 統合テストも同じ `Tests/Editor.UiTests/` に置く（L2 の C# のテストを 1 つのプロジェクトにまとめる）。[project-structure](../../project-structure.md) に足す。
4. **ジョブオブジェクトの登録のための Win32 の呼び出し（P/Invoke）。** Q-EDT-04 はエディタとランタイムのやり取りに P/Invoke を使わないと決めたもので、OS の API の呼び出しには触れていない。おすすめ: OS の API（ジョブオブジェクト、FR-EDT-15 のデバッガの判別）だけに P/Invoke を使ってよい、と読む。
