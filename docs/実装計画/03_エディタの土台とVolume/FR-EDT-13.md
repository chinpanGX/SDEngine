# FR-EDT-13 ランタイム接続の管理と状態表示

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) §2）、3.2 節の Q-EDT-13、3.3 節の U-03-6、3.4 節「起動（N-21-08、X-03、X-07）」「統合テストの置き場（X-04）」、§4 の S-15 とステータスバー、[40_検証](../../仕様書/品質/40_検証.md) §3.6（UI 自動化）、D-TST-09（統合テストと UI 自動化は `Tests/Editor.UiTests/`）、D-EDT-17 の (2)（OS の API には P/Invoke を使ってよい）、D-ENG-52、[csharp-editor](../../rules/csharp-editor.md)、規約から作った。FR-EDT-01 の通信（`EditorSession`、`RuntimeListener`）、FR-EDT-16 の照合（`HandshakeValidator`、`HandshakeRejected`）、FR-EDT-05 のステータスバー（`StatusBarViewModel`）、FR-EDT-04 の UI 自動化のプロジェクト（`Tests/Editor.UiTests/`、`EditorApp`）の上に作る。

### 受け入れ条件（仕様書のまま）

1. 接続状態の ViewModel テスト（機械判定）。
2. 統合テストで、`--null-render` のランタイムを起動し、接続状態が Connecting → Connected になる。Connected までの時間は暫定値（案）10 秒以内で進め、測った値を記録し、最後の人の確認で決める（[実装で確定すること](../../仕様書/実装で確定すること.md)）。
3. UI 自動化（FlaUI）で、ステータスバーの文字が Connecting → Connected の順に変わる。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Connection/RuntimeConnectionManager.cs` | `RuntimeConnectionManager`、`ConnectionState` | `RuntimeListener`（FR-EDT-01）を使う。起動の順序（N-21-08）: 127.0.0.1 の port 0 で待ち受け → OS が割り当てたポート、乱数の `session` トークン（128bit）、自分の PID を引数にしてランタイムを起動 → `Hello` → `HelloAck` → `InitProgress` → `RuntimeReady` → `AssetTableSet` → `ViewAttach` → 全体送り。状態は Connecting / Connected / Stopped。この要件では `RuntimeReady` を受けたときに Connected にする（全体送りの `SyncApplied` に移すのは FR-EDT-14）。FR-EDT-16 の `HandshakeRejected` を受けたら Stopped にし、理由を持つ。タイムアウトの暫定値（案）: 起動から接続まで 10 秒、初期化の進捗が 15 秒止まったら失敗・全体 120 秒。時計は `TimeProvider` で差し替えられるようにする |
| Editor.Core | `Connection/RuntimeProcessLauncher.cs` | `RuntimeProcessLauncher`、`IRuntimeProcess` | `Runtime.exe --editor 127.0.0.1:<port> --session <token> --editor-pid <pid>` を起動し、ジョブオブジェクト（`KILL_ON_JOB_CLOSE`）に入れる（N-21-08）。ジョブオブジェクトの Win32 の呼び出しは P/Invoke で書く（D-EDT-17 の (2)）。テストでは偽の実装に替える |
| Editor.Core | `Connection/ConnectionStatusViewModel.cs` | `ConnectionStatusViewModel` | ステータスバーの中央の文字（`Runtime: Connecting` など。S-15）と状態。変わったら FR-EDT-05 の `StatusBarViewModel.SetConnectionText` に渡す |
| Editor | `MainWindow.xaml`（変える） | ステータスバーの接続状態の要素 | FR-EDT-05 で置いた要素の `AutomationId` を `RuntimeConnectionStatus` にし、UI 自動化から読めるようにする（付いていれば変えない） |
| Editor | `App.xaml.cs`（変える） | — | 起動時に `RuntimeConnectionManager` を始め、`SynchronizationContext` を渡す。`ConnectionStatusViewModel` を `MainWindowViewModel` の `StatusBarViewModel` につなぐ。開発用の入口 `--port <固定> --no-spawn`（X-03、D-ENV-03）を受ける |
| Runtime.exe、EditorLink | `main.cpp`、`Runtime/EditorLink/EditorSession.cpp`（変える） | `--null-render`、`--session`、`--editor-pid`、`--connect-retry`、`--no-exit-on-disconnect` | D3D12 の初期化の前に接続し（失敗したら再試行）、`Hello` を送る。`InitProgress` のあと `RuntimeReady`。`--null-render` は GPU に描かない（D3D12 のデバイスもウィンドウも作らない。統合テスト用。21 §2 の冒頭）。`--no-exit-on-disconnect` のときは、切断でも `HelloReject`（FR-EDT-16）でも終わらずに待つ（X-03） |
| Editor.UiTests | `Tests/Editor.UiTests/Connection/ConnectionIntegrationTests.cs`、`StatusBarUiTests.cs` | `ConnectionIntegrationTests`、`StatusBarUiTests` | 実際の Runtime.exe と Editor.exe を起動する xUnit のテスト（L2。X-04、U-03-6）。統合テストも UI 自動化と同じプロジェクトに置く（D-TST-09） |

- FlaUI（UIA3。MIT）は決まった道具（U-03-6、[40_検証](../../仕様書/品質/40_検証.md) §3.6）。FR-EDT-04 で足したものと、`EditorApp` の起動の補助を使う。
- 対話のデスクトップが無いとき、UI 自動化と統合テストは理由付きの SKIP にする（40_検証 §3.2）。
- 起動の順序のうち、`AssetTableSet` はアセットの GUID の表（FR-PRJ-05）、`ViewAttach` は Scene View（FR-SV-01）、全体送りは FR-EDT-14 ができたときに足す。この要件では、その手前（`RuntimeReady`）までを通す。

### 手順

1. `RuntimeConnectionManager` と `ConnectionStatusViewModel` を、偽のランタイム（メモリ上の対と偽の `IRuntimeProcess`）で作る。状態の移り変わりとタイムアウトのテストを先に書く（下の 1）。
2. Runtime.exe に引数と `--null-render` を足し、`Hello`、`InitProgress`、`RuntimeReady` を送る。
3. `RuntimeProcessLauncher` を作る（ジョブオブジェクトの登録を含む）。
4. `Tests/Editor.UiTests/`（FR-EDT-04 で作ったもの）に統合テストを置く。`--null-render` のランタイムで Connecting → Connected と、かかった時間を記録するテストを書く（下の 2）。
5. `ConnectionStatusViewModel` を `StatusBarViewModel` につなぎ、FR-EDT-05 の `StatusBarViewModelTests` に、本物の接続状態がつながる行を足す（FR-EDT-05 の決まり）。Editor.exe のステータスバーの文字を読む UI 自動化のテストを書く（下の 3）。
6. 測った時間を、最後の人の確認のための記録に残す（[実装で確定すること](../../仕様書/実装で確定すること.md)）。
7. `Tests\RunTests.bat` を回す。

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

[Fact]
public void HandshakeRejected_MakesTheStateStopped_WithTheReason() { /* FR-EDT-16 の HandshakeRejected → Stopped と理由 */ }
```

```csharp
// Tests/Editor.UiTests/Connection/ConnectionIntegrationTests.cs（受け入れ条件 2）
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

// Tests/Editor.UiTests/Connection/StatusBarUiTests.cs（受け入れ条件 3）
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
| 1. 接続状態の ViewModel テスト | `RuntimeConnectionManagerTests`、`StatusBarViewModelTests`（足した行） | xUnit の結果（`Build/test-log.txt`） |
| 2. 統合テストで Connecting → Connected（10 秒以内） | `ConnectionIntegrationTests`（`--null-render`） | `Build/test-results.txt` の L2 の行と、`Build/test-log.txt` の測った時間 |
| 3. UI 自動化でステータスバーが Connecting → Connected | `StatusBarUiTests` | `Build/test-results.txt` の UI 自動化の行。対話のデスクトップが無いときは理由付きの SKIP の行 |
| （規約）警告 0 | `RunTests.bat` の L0 | `Build/test-results.txt` |

### 実装で確かめること

- ジョブオブジェクトの登録の動作（21 3.4 節「ハングと孤児」の最後: 実装の最初に確かめる。[実装で確定すること](../../仕様書/実装で確定すること.md) §2）。
- FlaUI で読むステータスバーの文字の変わり目を取りこぼさない読み方（文字の変更のイベントを使うか、短い間隔で読むか）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. Connected にする時点は、全体送りの `SyncApplied` を受けたとき（notes C §9.1）。全体送り（FR-EDT-14）ができるまでは `RuntimeReady` を受けたときにし、FR-EDT-14 で移す。
2. ステータスバーは、表の順で FR-EDT-05 がこの要件より前になった（D-PH-14）ので、ここでは作らず、FR-EDT-05 の `StatusBarViewModel.SetConnectionText` に接続状態をつなぐ（おすすめの「枠だけをここで置く」は、D-PH-14 に合わせて取りやめた）。
3. 統合テストは、UI 自動化と同じ `Tests/Editor.UiTests/` に置く（D-TST-09）。
4. ジョブオブジェクトの登録など OS の API には P/Invoke を使ってよい（D-EDT-17 の (2)。21 §1 の「P/Invoke を作らない」は、ランタイムとのやり取りの決まり）。FR-EDT-15 のデバッガの判別も同じ。
