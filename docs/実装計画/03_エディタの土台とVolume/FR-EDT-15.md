# FR-EDT-15 ランタイム停止時の継続と再起動

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) §2）、3.1 節の D-EDT-15、3.3 節の U-12、3.4 節「ハングと孤児（N-21-09、X-15、X-16）」「ギズモと面への配置（N-21-05、X-12、X-14）」「停止中のメニューからの作成（X-10）」「非機能の測り方（N-21-10）」、§4 の S-15、[40_検証](../../仕様書/品質/40_検証.md) §3.6、D-EDT-16（`CaptureFrame`）、D-EDT-17 の (2)（OS の API には P/Invoke を使ってよい）、D-TST-09、D-TST-10、D-ENG-52、決定記録（D-ENG-59。保存して読み直すシーンのファイル、D-EDT-21。`SetViewCamera`、D-EDT-31。`SetViewCamera` の距離と `QueryViewCameraResult` の項目）、規約から作った。FR-EDT-13 の接続の管理、FR-EDT-14 の全体送りと digest、FR-EDT-16 の照合（`HandshakeRejected`）の上に作る。表の順（D-PH-14）では、ランタイム画像の Scene View 表示（FR-SV-01）、移動・回転・拡大ギズモ（FR-SV-05）、Undo（FR-EDT-08）、描画データの受け渡し（FR-ECS-04）のあとにあるので、受け入れ条件 1〜4 をすべてこの要件で確かめる。

### 受け入れ条件（仕様書のまま）

1. ランタイムを強制終了すると、ステータスバーが Stopped になり、S-15 の停止の表示と再起動ボタンが出る（UI 自動化）。
2. 強制終了の後もエディタのプロセスが生きていて、編集データの digest が終了前と完全一致し、保存して読み直した結果も一致する（統合テスト。待つ時間は暫定値（案）5 秒で進め、測った値を記録し、最後の人の確認で決める。[実装で確定すること](../../仕様書/実装で確定すること.md)）。
3. ボタンを押すと Connected に戻り、起動し直した後の画像が、終了前の画像と D-TST-04 の画像テストの許容値の範囲で一致する。
4. ギズモのドラッグ中の切断で、値が `GizmoBegin` の時点に戻り、Undo の項目が増えない（L1）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Connection/RuntimeConnectionManager.cs`（足す） | 切断の検知、`Disconnected` イベント、`RestartCommand` | 切断に気づいたら Stopped にし、終了コードを持ち、`Disconnected` を出す。再起動はボタンだけで、自動では再起動しない（X-15）。再起動したら全体送り（きっかけ `Connect`）。ビューは `ViewAttach` のあとに、最後に知ったカメラを `SetViewCamera{viewId, position, rotation, speed, distance}` で送り直し、注視点までの距離で回転の中心も戻す（FR-SV-03 で作ったもの。D-EDT-21、D-EDT-31） |
| Editor.Core | `Connection/HangDetector.cs` | `HangDetector`、`HangState` | 両側の `Heartbeat`（暫定値（案）1 秒）。心拍が途絶えたら「応答なし」（3 秒）、心拍は来るが `frameIndex` が進まないなら「メインループの停止」（10 秒）。`busy` の予告があればその時間まで待つ（既定 60 秒）。デバッガがつながっていれば「デバッガで停止中」。どの場合も自動で強制終了せず、[待つ] / [強制終了して再起動] を利用者が選ぶ（X-16） |
| Editor.Core | `Connection/DebuggerProbe.cs` | `IDebuggerProbe`、`DebuggerProbe` | 別のプロセスにデバッガがつながっているかを `CheckRemoteDebuggerPresent` で調べる。P/Invoke で書く（D-EDT-17 の (2)）。テストでは偽の実装に替える |
| Editor.Core | `Connection/RuntimeRequiredGuard.cs` | `RuntimeRequiredGuard` | ランタイムが止まっている間は、ランタイムの協力が要る操作のコマンド（モデルの配置、深度からのピッキングなど）を使えなくし、「ランタイムを起動してください」を出す。データの編集と保存と Undo は使える（U-12） |
| Editor.Core | `Connection/RuntimeStoppedViewModel.cs` | `RuntimeStoppedViewModel` | S-15 の表示: `Runtime stopped`、終了コード、`[ Restart Runtime ]`。ハングのときの [待つ] / [強制終了して再起動]。FR-EDT-16 の `HandshakeRejected` のときは、同じ場所に理由（`Runtime version mismatch. Rebuild Runtime.`）を出す |
| Editor.Core | `SceneView/GizmoSession.cs`（FR-SV-05 で作ったもの。つなぐだけ） | — | `RuntimeConnectionManager.Disconnected` を受けたら、FR-SV-05 の切断の処理（開始の値に戻し、Undo を積まない）を呼ぶ |
| Editor | `SceneView/SceneViewPanel.xaml`（変える） | S-15 の表示 | Scene View のパネル（FR-SV-01）の中に置く。Stopped の間は `SceneViewHost` を隠して、同じ場所に WPF で S-15 の表示を出す（`HwndHost` の上には WPF を重ねて描けないため）。要素に `AutomationId`（`RuntimeStoppedText`、`RestartRuntimeButton`）を付ける |
| EditorLink、Runtime.exe | `Runtime/EditorLink/EditorSession.cpp`、`main.cpp`（変える） | `Heartbeat`、`--editor-pid` の見張り、`Shutdown` | ネットワークスレッドがメインループの `frameIndex` を載せて心拍を返す。エディタのプロセスが無くなったら、暫定値（案）2 秒で終わる。エディタの心拍の途絶では終了しない。`Shutdown` を受けたら後片付けをして終わる（N-21-09） |
| Editor | `App.xaml.cs`（変える） | 終了の処理 | 保存の確認のあとで `Shutdown` を送って暫定値（案）3 秒待ち、終わらなければ強制終了する |
| Editor.UiTests | `Tests/Editor.UiTests/Common/PngDiff.cs` | `PngDiff` | 2 枚の PNG の平均絶対誤差と最大誤差を、FR-TST-01 の `CompareImages` と同じ定義で求め、`Tests/tolerances.json` の画像テストの行（D-TST-04）で判定する |

- 孤児の対策は、ジョブオブジェクト（`KILL_ON_JOB_CLOSE`。FR-EDT-13 で登録）と `--editor-pid` の見張りの両方（N-21-09）。
- 停止中のメニューからの作成を、エディタが `ViewCamera` で最後に知った注視点（知らなければ原点）に作る（X-10）。作成のメニュー（Hierarchy の作成メニュー FR-HIE-03、配置 FR-PLC-01）は表でこの要件より後にあるので、それを作るときに、この要件の `ConnectionState` を見て行う。

### 手順

1. `HangDetector` を時計と `IDebuggerProbe` を差し替えて作る。応答なし、メインループの停止、`busy`、デバッガのテストを先に書く（下の 1）。
2. 切断の検知、`RestartCommand`、`RuntimeRequiredGuard`、`RuntimeStoppedViewModel` を作り、ViewModel のテストを書く（下の 2）。
3. `Disconnected` を `GizmoSession` につなぎ、ドラッグ中の切断のテストを書く（下の 3。受け入れ条件 4）。
4. EditorLink の心拍、`--editor-pid` の見張り、`Shutdown` を作る。
5. 統合テストを書く（下の 4。受け入れ条件 2、3 の前半）。`--null-render` のランタイムに接続し、ランタイムを強制終了し、5 秒待ってから、エディタのデータの digest（FR-EDT-14 の `SceneDigest`）と、保存して読み直した結果（FR-ECS-06 の `SceneYaml`）を比べる。再起動して Connected に戻ることも確かめる。孤児のテスト（エディタ役のプロセスを強制終了するとランタイムが終わる）も足す。
6. 画像の統合テストを書く（下の 5。受け入れ条件 3 の後半）。描いた結果を確かめるので、ランタイムは GPU と Debug Layer を有効にして起動する（D-TST-10）。カメラは、再起動後の `ViewAttach` のあとにエディタが `SetViewCamera` で終了前のカメラ（位置、向き、速度と、注視点までの距離）に戻す（D-EDT-21、D-EDT-31）。終了前と再起動後に `CaptureFrame{viewId, path, editorOverlay: false}`（D-EDT-16）で画像を書き、`PngDiff` で比べる。
7. `SceneViewPanel.xaml` に S-15 の表示を置き、UI 自動化のテストを書く（下の 6。受け入れ条件 1）。
8. `Tests\RunTests.bat` を回す。

### テストコード

```csharp
// Tests/Editor.Tests/Connection/HangDetectorTests.cs
[Fact]
public void NoHeartbeatForThreeSeconds_IsNotResponding_AndNeverKillsTheProcess()
{
    var time = new TestTimeProvider();
    var process = new FakeRuntimeProcess();
    var detector = new HangDetector(time, process, new FakeDebuggerProbe(attached: false));
    detector.OnHeartbeat(frameIndex: 10);
    time.Advance(TimeSpan.FromSeconds(3.1));
    Assert.Equal(HangState.NotResponding, detector.State);
    Assert.False(process.WasKilled);
}

[Fact]
public void HeartbeatWithoutFrameProgressForTenSeconds_IsMainLoopStalled() { }
[Fact]
public void BusyNotice_ExtendsTheWait() { }
[Fact]
public void AttachedDebugger_IsStoppedInDebugger() { }

// Tests/Editor.Tests/Connection/RuntimeStoppedTests.cs
[Fact]
public void Disconnect_ShowsStoppedWithExitCode_AndDoesNotRestartAutomatically() { }
[Fact]
public void RuntimeRequiredCommands_AreDisabledWhileStopped_ButEditAndSaveAreNot() { }
[Fact]
public void HandshakeRejected_ShowsTheRebuildMessageInTheStoppedView() { }

// Tests/Editor.Tests/Connection/GizmoDisconnectTests.cs（受け入れ条件 4。L1）
[Fact]
public void DisconnectDuringGizmoDrag_RestoresBeginValues_AndAddsNoUndo()
{
    // RuntimeConnectionManager（偽のランタイム）と GizmoSession と UndoStack をつなぐ →
    // GizmoBegin → GizmoUpdate(3, 0, 0) → 偽のランタイムの切断 → localPosition は開始の値、Undo の項目数は変わらない
}
```

```csharp
// Tests/Editor.UiTests/Connection/RuntimeStopIntegrationTests.cs（受け入れ条件 2、3 の前半）
[Fact]
public async Task KillingTheRuntime_KeepsEditorDataDigestAndSaveReload()
{
    using var session = await EditorTestSession.ConnectToNullRenderRuntimeAsync(SampleScenes.ThreeLevelHierarchy);
    var before = SceneDigest.Compute(session.Document);
    session.Runtime.Kill();
    await Task.Delay(TimeSpan.FromSeconds(5));                         // 暫定値（案）
    Assert.Equal(ConnectionState.Stopped, session.Manager.State);
    Assert.Equal(before, SceneDigest.Compute(session.Document));
    var reloaded = SceneYaml.Read(SceneYaml.Write(session.Document, session.Schema), session.Schema);
    Assert.Equal(before, SceneDigest.Compute(reloaded));

    session.Manager.RestartCommand.Execute(null);
    await session.Manager.WaitForStateAsync(ConnectionState.Connected, TimeSpan.FromSeconds(10));
}

// Tests/Editor.UiTests/Connection/RuntimeRestartImageTests.cs（受け入れ条件 3 の後半。GPU と Debug Layer。D-TST-10）
[Fact]
public async Task ImageAfterRestart_MatchesImageBeforeKill()
{
    // GPU のランタイムに接続 → CaptureFrame(editorOverlay: false) で before.png →
    // ランタイムを強制終了 → RestartCommand → Connected → SetViewCamera で終了前のカメラに戻ったのを QueryViewCamera で待つ（QueryViewCameraResult の位置、向き、注視点、距離が終了前と同じ。D-EDT-21、D-EDT-31）→ CaptureFrame で after.png →
    // PngDiff が D-TST-04 の画像テストの許容値の範囲。GPU が無いときは理由付きの SKIP
}

// Tests/Editor.UiTests/Connection/RuntimeStoppedUiTests.cs（受け入れ条件 1）
[Fact]
public void KillingTheRuntime_ShowsStoppedStatusAndRestartButton()
{
    // Editor.exe を起動し Connected を待つ → ランタイムのプロセスを強制終了 →
    // ステータスバーが "Runtime: Stopped"、RuntimeStoppedText が "Runtime stopped"、RestartRuntimeButton がある
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. Stopped と S-15 の表示 | `RuntimeStoppedUiTests` | `Build/test-results.txt` の UI 自動化の行。対話のデスクトップが無いときは理由付きの SKIP の行 |
| 2. エディタが生きていて digest と保存が一致 | `RuntimeStopIntegrationTests`（`--null-render`。待つ時間を記録） | `Build/test-results.txt` の L2 の行、`Build/test-log.txt` の測った時間 |
| 3. Connected に戻る | `RuntimeStopIntegrationTests` の後半 | 同上 |
| 3. 起動し直した後の画像が一致 | `RuntimeRestartImageTests`（GPU と Debug Layer。D-TST-10） | `Build/test-results.txt` の L2 の行、2 枚の画像と誤差の値。GPU が無いときは理由付きの SKIP の行 |
| 4. ギズモの切断 | `GizmoDisconnectTests`（L1） | xUnit の結果（`Build/test-log.txt`） |
| ハング、自動で再起動しない、停止中の操作、版が合わないときの表示 | `HangDetectorTests`、`RuntimeStoppedTests` | xUnit の結果 |
| （規約）警告 0 | `RunTests.bat` の L0 | `Build/test-results.txt` |

### 実装で確かめること

- 別のプロセスにデバッガがつながっているかの判別（`CheckRemoteDebuggerPresent`）の動作（21 3.4 節「ハングと孤児」: 実装の最初に確かめる。[実装で確定すること](../../仕様書/実装で確定すること.md) §2）。
- 強制終了から Stopped になるまでの時間。測った値を記録する。
- `PngDiff` の誤差が、同じ 2 枚で C++ の `CompareImages` と同じ値になるか（FR-TST-01 の共有のテスト用の画像で確かめる）。
- 再起動したランタイムのカメラが終了前と同じか。Scene View のカメラはランタイムが持ち、エディタは `ViewCamera` で最後に知ったカメラ（注視点、向き、距離、速度）を `ViewAttach` のあとに `SetViewCamera` で送り直す（D-EDT-21、D-EDT-31。FR-SV-03 で作る）ので、送り直しが画像の取得より先に終わるのを待つ。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 受け入れ条件 3 の画像の部分は、表の順が描画データの受け渡し（FR-ECS-04）と Scene View（FR-SV-01）のあとになった（D-PH-14）ので、この要件で確かめる。ランタイムは GPU と Debug Layer を有効にして起動し（D-TST-10）、画像は `CaptureFrame`（D-EDT-16）で取る（おすすめの「後で確かめ、それまで実装済み・未検証」は、D-PH-14 に合わせて取りやめた）。
2. S-15 の表示は、Scene View（FR-SV-01）が前にできているので、はじめから Scene View のパネルの中に置く（おすすめの「メインウィンドウの中央に置き、FR-SV-01 で移す」は、D-PH-14 に合わせて取りやめた）。
3. 受け入れ条件 4（ギズモの切断）は、FR-SV-05 の `GizmoSession` の切断の処理（開始の値に戻し、Undo を積まない）を、この要件の `RuntimeConnectionManager.Disconnected` につないで、L1 で確かめる（おすすめの「FR-SV-05 で作り、それまで未検証」は、FR-SV-05 と FR-EDT-08 が前になったので、つなぐ所だけをこの要件に残した）。
4. 受け入れ条件 3 の「起動し直した後の画像が一致」のカメラは、`SetViewCamera`（D-EDT-21。表で前の FR-SV-03 で作る）で終了前のカメラに戻して満たす。注視点までの距離も送り、回転の中心を戻す（D-EDT-31）。
