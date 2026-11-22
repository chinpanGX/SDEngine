# FR-EDT-15 ランタイム停止時の継続と再起動

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) §2）、3.1 節の D-EDT-15、3.3 節の U-12、3.4 節「ハングと孤児（N-21-09、X-15、X-16）」「ギズモと面への配置（N-21-05、X-12、X-14）」「停止中のメニューからの作成（X-10）」「非機能の測り方（N-21-10）」、§4 の S-15、[40_検証](../../仕様書/品質/40_検証.md) §3.6、規約から作った。FR-EDT-13 の接続の管理と、FR-EDT-14 の全体送りと digest の上に作る。

### 受け入れ条件（仕様書のまま）

1. ランタイムを強制終了すると、ステータスバーが Stopped になり、S-15 の停止の表示と再起動ボタンが出る（UI 自動化）。
2. 強制終了の後もエディタのプロセスが生きていて、編集データの digest が終了前と完全一致し、保存して読み直した結果も一致する（統合テスト。待つ時間は暫定値（案）5 秒で進め、測った値を記録し、最後の人の確認で決める。[実装で確定すること](../../仕様書/実装で確定すること.md)）。
3. ボタンを押すと Connected に戻り、起動し直した後の画像が、終了前の画像と D-TST-04 の画像テストの許容値の範囲で一致する。
4. ギズモのドラッグ中の切断で、値が `GizmoBegin` の時点に戻り、Undo の項目が増えない（L1）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Connection/RuntimeConnectionManager.cs`（足す） | 切断の検知、`RestartCommand` | 切断に気づいたら Stopped にし、終了コードを持つ。再起動はボタンだけで、自動では再起動しない（X-15）。再起動したら全体送り（きっかけ `Connect`） |
| Editor.Core | `Connection/HangDetector.cs` | `HangDetector`、`HangState` | 両側の `Heartbeat`（暫定値（案）1 秒）。心拍が途絶えたら「応答なし」（3 秒）、心拍は来るが `frameIndex` が進まないなら「メインループの停止」（10 秒）。`busy` の予告があればその時間まで待つ（既定 60 秒）。デバッガがつながっていれば「デバッガで停止中」。どの場合も自動で強制終了せず、[待つ] / [強制終了して再起動] を利用者が選ぶ（X-16） |
| Editor.Core | `Connection/RuntimeRequiredGuard.cs` | `RuntimeRequiredGuard` | ランタイムが止まっている間は、ランタイムの協力が要る操作のコマンドを使えなくし、「ランタイムを起動してください」を出す。データの編集と保存と Undo は使える（U-12） |
| Editor.Core | `Connection/RuntimeStoppedViewModel.cs` | `RuntimeStoppedViewModel` | S-15 の表示: `Runtime stopped`、終了コード、`[ Restart Runtime ]`。ハングのときの [待つ] / [強制終了して再起動] |
| Editor | `MainWindow.xaml`（変える） | S-15 の表示 | ビューポートの場所に WPF で描く（S-15）。要素に `AutomationId` を付ける。置く場所は「確認したいこと」の 2 |
| Runtime.exe | `main.cpp`、`EditorLink.cpp`（変える） | `Heartbeat`、`--editor-pid` の見張り、`Shutdown` | ネットワークスレッドがメインループの `frameIndex` を載せて心拍を返す。エディタのプロセスが無くなったら、暫定値（案）2 秒で終わる。エディタの心拍の途絶では終了しない。`Shutdown` を受けたら後片付けをして終わる（N-21-09） |
| Editor | `App.xaml.cs`（変える） | 終了の処理 | 保存の確認のあとで `Shutdown` を送って暫定値（案）3 秒待ち、終わらなければ強制終了する |

- 孤児の対策は、ジョブオブジェクト（`KILL_ON_JOB_CLOSE`。FR-EDT-13 で登録）と `--editor-pid` の見張りの両方（N-21-09）。
- 停止中のメニューからの作成を、エディタが `ViewCamera` で最後に知った注視点（知らなければ原点）に作る（X-10）のは、作成のメニュー（Hierarchy、GameObject メニュー）を作るときに、この要件の `ConnectionState` を見て行う。

### 手順

1. `HangDetector` を時計を差し替えて作る。応答なし、メインループの停止、`busy`、デバッガのテストを先に書く（下の 1）。
2. 切断の検知、`RestartCommand`、`RuntimeRequiredGuard`、`RuntimeStoppedViewModel` を作り、ViewModel のテストを書く（下の 2）。
3. Runtime.exe の心拍、`--editor-pid` の見張り、`Shutdown` を作る。
4. 統合テストを書く（下の 3。受け入れ条件 2）。偽のエディタのデータで接続し、ランタイムを強制終了し、5 秒待ってから、エディタのデータの digest（FR-EDT-14 の `SceneDigest`）と、保存して読み直した結果（FR-ECS-06 の `SceneJson`）を比べる。再起動して Connected に戻ることも確かめる。孤児のテスト（エディタ役のプロセスを強制終了するとランタイムが終わる）も足す。
5. S-15 の表示を置き、UI 自動化のテストを書く（下の 4。受け入れ条件 1）。
6. 受け入れ条件 3 の画像と、4 のギズモは「確認したいこと」の 1、3 に従う。

### テストコード

```csharp
// Tests/Editor.Tests/Connection/HangDetectorTests.cs
[Fact]
public void NoHeartbeatForThreeSeconds_IsNotResponding_AndNeverKillsTheProcess()
{
    var time = new TestTimeProvider();
    var process = new FakeRuntimeProcess();
    var detector = new HangDetector(time, process);
    detector.OnHeartbeat(frameIndex: 10);
    time.Advance(TimeSpan.FromSeconds(3.1));
    Assert.Equal(HangState.NotResponding, detector.State);
    Assert.False(process.WasKilled);
}

[Fact]
public void HeartbeatWithoutFrameProgressForTenSeconds_IsMainLoopStalled() { }
[Fact]
public void BusyNotice_ExtendsTheWait() { }

// Tests/Editor.Tests/Connection/RuntimeStoppedTests.cs
[Fact]
public void Disconnect_ShowsStoppedWithExitCode_AndDoesNotRestartAutomatically() { }
[Fact]
public void RuntimeRequiredCommands_AreDisabledWhileStopped_ButEditAndSaveAreNot() { }

// 統合テスト RuntimeStopIntegrationTests.cs（受け入れ条件 2）
[Fact]
public async Task KillingTheRuntime_KeepsEditorDataDigestAndSaveReload()
{
    using var session = await EditorSession.ConnectToNullRenderRuntimeAsync(SampleScenes.ThreeLevelHierarchy);
    var before = SceneDigest.Compute(session.Document);
    session.Runtime.Kill();
    await Task.Delay(TimeSpan.FromSeconds(5));                         // 暫定値（案）
    Assert.Equal(ConnectionState.Stopped, session.Manager.State);
    Assert.Equal(before, SceneDigest.Compute(session.Document));
    var reloaded = SceneJson.Read(SceneJson.Write(session.Document, session.Schema), session.Schema);
    Assert.Equal(before, SceneDigest.Compute(reloaded));

    session.Manager.RestartCommand.Execute(null);
    await session.Manager.WaitForStateAsync(ConnectionState.Connected, TimeSpan.FromSeconds(10));
}

// UI 自動化 RuntimeStoppedUiTests.cs（受け入れ条件 1）
[Fact]
public void KillingTheRuntime_ShowsStoppedStatusAndRestartButton()
{
    // Editor.exe を起動し Connected を待つ → ランタイムのプロセスを強制終了 →
    // ステータスバーが "Runtime: Stopped"、"Runtime stopped" の文字と "Restart Runtime" のボタンがある
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. Stopped と S-15 の表示 | `RuntimeStoppedUiTests` | `Build/test-results.txt` の UI 自動化の行 |
| 2. エディタが生きていて digest と保存が一致 | `RuntimeStopIntegrationTests`（待つ時間を記録） | `Build/test-results.txt` の L2 の行、`Build/test-log.txt` の測った時間 |
| 3. Connected に戻る | `RuntimeStopIntegrationTests` の後半 | 同上 |
| 3. 起動し直した後の画像が一致 | 描画データの取り出し（FR-ECS-04）のあと（まとまりの表の補足） | — |
| 4. ギズモの切断 | 「確認したいこと」の 3 | — |
| ハング、自動で再起動しない、停止中の操作 | `HangDetectorTests`、`RuntimeStoppedTests` | xUnit の結果 |
| （規約）警告 0 | `RunTests.bat` の L0 | `Build/test-results.txt` |

### 実装で確かめること

- 別のプロセスにデバッガがつながっているかの判別（`CheckRemoteDebuggerPresent`）の動作（21 3.4 節「ハングと孤児」: 実装の最初に確かめる。[実装で確定すること](../../仕様書/実装で確定すること.md) §2）。
- 強制終了から Stopped になるまでの時間。測った値を記録する。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **受け入れ条件 3 の画像の部分。** まとまりの表の補足のとおり、描画データの取り出し（FR-ECS-04）のあとに確かめる。それまでは状態を「実装済み・未検証」にして、補足に理由を書く、でよいか。
2. **S-15 の表示を置く場所。** S-15 は Scene View の中の表示だが、Scene View（FR-SV-01）はまとまりの表でこの要件より後にある。おすすめ: この要件では、メインウィンドウの中央（Scene View が入る場所）に S-15 の表示を置き、FR-SV-01 で Scene View のパネルの中に移す。
3. **受け入れ条件 4（ギズモの切断）を、いつ作って確かめるか。** ギズモ（FR-SV-05）と Undo（FR-EDT-08）は、まとまりの表でこの要件より後にある。おすすめ: 切断でドラッグを取りやめる処理とテストは FR-SV-05 で作り、それまで 4 の行は「未検証」と書く。この要件では、切断を受け取る窓口（`RuntimeConnectionManager` の切断のイベント）までを作る。
