# FR-TIME-01 時間の一時停止とコマ送り

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) §2）、§3.1 の D-EDT-14、§4 の S-01（ツールバーの `[>] [||] [>|]`）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節「再生状態ごとの書き込み者（N-21-04、X-01）」（メッセージの初版は notes C §3。N-21-01）、D-ECS-09（システムの動く時の区別）、D-ENG-52（ランタイム側の通信は `Runtime/EditorLink/`）、規約から作った。FR-ECS-03 の `SystemRunner` と `SystemDesc`、FR-EDT-05 の `IPlaybackControls` の上に作る。再生と停止（FR-TIME-02）、経過時間と Time Scale（FR-TIME-03）と同じ部品を使う。表の順（D-PH-14）では、シーン全体送信と差分同期（FR-EDT-14）のあとにある。

### 受け入れ条件（仕様書のまま）

1. コマ送りで 1 フレームだけ進む。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Scene | `Scene/PlayState.h` | `SDEngine::Scene::PlayState` | `enum class`。`Stopped`、`Playing`、`Paused`（21 3.4 節の表の列） |
| Scene | `Scene/PlayController.h/.cpp` | `SDEngine::Scene::PlayController`、`FrameAdvance` | 再生状態を持つ。`SetState(PlayState)`、`RequestStep()`（Paused のときだけ受ける）。`BeginFrame()` は `FrameAdvance{run_play_only, is_step}` を返す。Paused でコマ送りを受けたら、次のフレームだけ `run_play_only` と `is_step` を真にし、すぐ Paused に戻る |
| Scene | `Scene/PlayController.h`（同上） | `STEP_DELTA_SECONDS` | コマ送りの 1 フレームでシステムに渡す経過時間。固定の 1/60 秒（60 fps の 1 フレーム。NFR-07）。Time Scale は FR-TIME-03 の `GameClock` がこの値に掛ける |
| Scene | `Scene/SystemRunner.cpp`（変える） | — | `FrameAdvance::run_play_only` が偽のフレームは、`SystemDesc` の動く時の区別が「再生中だけ」のシステムを回さない。「常に」のシステム（Transform、描画データの取り出し）は毎フレーム回す（D-ECS-09） |
| EditorLink | `Runtime/EditorLink/Protocol/Messages.h`（足す） | `SetPlayState`（cmd、`seq` 無し）、`PlayStateChanged`（evt） | `SetPlayState` は `stopped` / `playing` / `paused` と、`paused` のときだけの `stepFrame`（notes C §3.4）。ランタイムは変わったら `PlayStateChanged` で `state` と `frameIndex` を返す（notes C §3.6） |
| EditorLink | `Runtime/EditorLink/EditorSession.cpp`（足す） | — | `SetPlayState` を受けて `PlayController` に渡す（フレームの先頭の命令の反映で） |
| Runtime.exe | `main.cpp`（変える） | — | `FrameAdvance::is_step` のフレームは、実際の経過時間の代わりに `STEP_DELTA_SECONDS` を `SystemRunner` に渡す |
| Editor.Core | `Playback/PlaybackViewModel.cs` | `PlaybackViewModel` | FR-EDT-05 の `IPlaybackControls` を実装する。`PlayCommand`、`PauseCommand`、`StepCommand`（`CommunityToolkit.Mvvm` の `RelayCommand`）。`StepCommand` は Paused のときだけ使える。押したら `SetPlayState` を送る。表示の状態は `PlayStateChanged` で更新する |
| Editor.Core | `Shell/MainWindowViewModel.cs`（変える） | — | `UnavailablePlaybackControls` を `PlaybackViewModel` に差し替える |

- ツールバーのボタン（S-01）は、メニュー・ツールバー・ステータスバー（FR-EDT-05）で画面に置いてある。この要件では、その口に `PlaybackViewModel` をつなぐ。
- `PlayController` は毎フレーム呼ばれるので、ヒープを確保しない（D-ENG-37）。

### 手順

1. `PlayState`、`PlayController` を作る。コマ送りのテストを先に書く（下の 1）。
2. `SystemRunner` を `PlayController` につなぎ、「再生中だけ」のテスト用のシステムと「常に」のテスト用のシステムで、コマ送りで 1 回だけ動くこと、「常に」のほうは Paused でも動くことのテストを書く（下の 2）。
3. メッセージを足し、EditorLink で受ける。Runtime.exe でコマ送りのフレームに `STEP_DELTA_SECONDS` を渡す。
4. `PlaybackViewModel` を作り、C# のテストを書く（下の 3）。
5. `MainWindowViewModel` で差し替え、FR-EDT-05 の `ToolbarViewModelTests` に、本物の再生のコマンドがつながる行を足す（FR-EDT-05 の決まり）。
6. `Tests\RunTests.bat` を回す。

### テストコード

```cpp
// Tests/Runtime.Tests/Scene/PlayControllerTests.cpp（受け入れ条件 1）
TEST_CASE("a step while paused runs exactly one frame and returns to paused")
{
    SDEngine::Scene::PlayController controller;
    controller.SetState(SDEngine::Scene::PlayState::Playing);
    controller.SetState(SDEngine::Scene::PlayState::Paused);
    CHECK_FALSE(controller.BeginFrame().run_play_only);

    controller.RequestStep();
    const auto step = controller.BeginFrame();   // コマ送りの 1 フレーム
    CHECK(step.run_play_only);
    CHECK(step.is_step);
    CHECK_FALSE(controller.BeginFrame().run_play_only);
    CHECK(controller.GetState() == SDEngine::Scene::PlayState::Paused);
}

TEST_CASE("a step request is ignored unless paused")
{
    // Stopped と Playing のときの RequestStep は何もしない
}

// Tests/Runtime.Tests/Scene/StepFrameTests.cpp（受け入れ条件 1。システムを通して）
TEST_CASE("a play-only system runs once per step and not while paused")
{
    // 「再生中だけ」の数えるシステムと「常に」の数えるシステムを置いた SystemRunner で、
    // Paused のまま 5 フレーム → 再生中だけ 0 回、常に 5 回。コマ送り → 再生中だけ 1 回。
    // さらに 5 フレーム → 再生中だけ 1 回のまま。コマ送りで渡した経過時間が STEP_DELTA_SECONDS（1/60 秒）
}
```

```csharp
// Tests/Editor.Tests/Playback/PlaybackViewModelTests.cs
[Fact]
public void Step_IsEnabledOnlyWhilePaused_AndSendsStepFrame()
{
    var sent = new List<Envelope>();
    var viewModel = new PlaybackViewModel(sent.Add);
    Assert.False(viewModel.StepCommand.CanExecute(null));
    viewModel.OnPlayStateChanged("paused");
    Assert.True(viewModel.StepCommand.CanExecute(null));
    viewModel.StepCommand.Execute(null);
    Assert.Equal("SetPlayState", sent.Single().Type);
    Assert.True(sent.Single().Body["stepFrame"]!.GetValue<bool>());
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. コマ送りで 1 フレームだけ進む | `PlayControllerTests`、`StepFrameTests` | doctest の結果（`Build/test-log.txt`） |
| エディタから送る命令とツールバーのつながり | `PlaybackViewModelTests`、`ToolbarViewModelTests`（足した行） | xUnit の結果（`Build/test-log.txt`） |
| （規約）警告 0 | `RunTests.bat` の L0 | `Build/test-results.txt` |

### 実装で確かめること

- `SetPlayState` の `stepFrame` の本文の形（notes C §3.4 は「`StepFrame`（`paused` のときだけ）」とだけ書く）。`{"state": "paused", "stepFrame": true}` の形で進め、生成した C# の型で読み書きできることを確かめる。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. コマ送りの 1 フレームでシステムに渡す経過時間は、固定の 1/60 秒（NFR-07 の 60 fps の 1 フレーム）に Time Scale を掛けた値にする。実際の経過時間は使わない（止めていた時間の長さで結果が変わるため）。Time Scale を掛けるのは FR-TIME-03 の `GameClock`。
2. 編集中も動くシステムの印は、D-ECS-09 のとおり、`SystemDesc` の動く時の区別（「常に」と「再生中だけ」。既定は「再生中だけ」）で表す。Transform と描画データの取り出しは「常に」。
