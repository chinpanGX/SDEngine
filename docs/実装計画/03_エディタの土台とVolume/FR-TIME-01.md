# FR-TIME-01 時間の一時停止とコマ送り

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[17_アニメーションと時刻](../../仕様書/キャラクター/17_アニメーションと時刻.md) §2）、§3.1 の D-EDT-14、§4 の S-01（ツールバーの `[>] [||] [>|]`）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節「再生状態ごとの書き込み者（N-21-04、X-01）」（メッセージの初版は notes C §3。N-21-01）、規約から作った。FR-ECS-03 の `SystemRunner` の上に作る。再生と停止（FR-TIME-02）、経過時間と Time Scale（FR-TIME-03）と同じ部品を使う。

### 受け入れ条件（仕様書のまま）

1. コマ送りで 1 フレームだけ進む。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Scene | `Scene/PlayState.h` | `SDEngine::Scene::PlayState` | `enum class`。`Stopped`、`Playing`、`Paused`（21 3.4 節の表の列） |
| Scene | `Scene/PlayController.h/.cpp` | `SDEngine::Scene::PlayController` | 再生状態を持つ。`SetState(PlayState)`、`RequestStep()`（Paused のときだけ受ける）、`BeginFrame()` は「このフレームで、再生中だけ動くシステムを回すか」を返す。Paused でコマ送りを受けたら、次のフレームだけ真を返し、すぐ Paused に戻る |
| Scene | `Scene/SystemRunner.cpp`（変える） | — | `PlayController::BeginFrame()` の結果で、再生中だけ動くシステムを回すか決める（システムの印は FR-TIME-02 の「確認したいこと」の 1） |
| Core（メッセージ） | `Protocol/Messages.h`（足す） | `SetPlayState`（cmd、`seq` 無し）、`PlayStateChanged`（evt） | `SetPlayState` は `stopped` / `playing` / `paused` と、`paused` のときだけの `StepFrame`（notes C §3.4）。ランタイムは変わったら `PlayStateChanged` で `state` と `frameIndex` を返す（notes C §3.6） |
| Runtime.exe | `EditorLink.cpp`（足す） | — | `SetPlayState` を受けて `PlayController` に渡す（フレームの先頭の命令の反映で） |
| Editor.Core | `Playback/PlaybackViewModel.cs` | `PlaybackViewModel` | `PlayCommand`、`PauseCommand`、`StepCommand`（`CommunityToolkit.Mvvm` の `RelayCommand`）。`StepCommand` は Paused のときだけ使える。押したら `SetPlayState` を送る。表示の状態は `PlayStateChanged` で更新する |

- ツールバーのボタン（S-01）を画面に置くのは、メニュー・ツールバー・ステータスバー（FR-EDT-05）。この要件では ViewModel までを作る。
- `PlayController` は毎フレーム呼ばれるので、ヒープを確保しない（D-ENG-37）。

### 手順

1. `PlayState`、`PlayController` を作る。コマ送りのテストを先に書く（下の 1）。
2. `SystemRunner` を `PlayController` につなぎ、再生中だけ動くテスト用のシステムで、コマ送りで 1 回だけ動くテストを書く（下の 2）。
3. メッセージを足し、Runtime.exe で受ける。
4. `PlaybackViewModel` を作り、C# のテストを書く（下の 3）。

### テストコード

```cpp
// Tests/Runtime.Tests/Scene/PlayControllerTests.cpp（受け入れ条件 1）
TEST_CASE("a step while paused runs exactly one frame and returns to paused")
{
    SDEngine::Scene::PlayController controller;
    controller.SetState(SDEngine::Scene::PlayState::Playing);
    controller.SetState(SDEngine::Scene::PlayState::Paused);
    CHECK_FALSE(controller.BeginFrame());

    controller.RequestStep();
    CHECK(controller.BeginFrame());   // コマ送りの 1 フレーム
    CHECK_FALSE(controller.BeginFrame());
    CHECK(controller.GetState() == SDEngine::Scene::PlayState::Paused);
}

TEST_CASE("a step request is ignored unless paused")
{
    // Stopped と Playing のときの RequestStep は何もしない
}

// Tests/Runtime.Tests/Scene/StepFrameTests.cpp（受け入れ条件 1。システムを通して）
TEST_CASE("a play-only system runs once per step and not while paused")
{
    // 再生中だけ動く数えるシステムを置いた SystemRunner で、Paused のまま 5 フレーム → 0 回、
    // コマ送り → 1 回、さらに 5 フレーム → 1 回のまま。コマ送りで進んだ経過時間が 1 フレームぶんだけ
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
| エディタから送る命令 | `PlaybackViewModelTests` | xUnit の結果（`Build/test-log.txt`） |
| （規約）警告 0 | `RunTests.bat` の L0 | `Build/test-results.txt` |

### 実装で確かめること

- `SetPlayState` の `StepFrame` の本文の形（notes C §3.4 は「`StepFrame`（`paused` のときだけ）」とだけ書く）。`{"state": "paused", "stepFrame": true}` の形で進め、生成した C# の型で読み書きできることを確かめる。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **コマ送りの 1 フレームでシステムに渡す経過時間。** 仕様書に無い。おすすめ: 固定の 1/60 秒（60 fps の 1 フレーム。NFR-07）に Time Scale を掛けた値。実際の経過時間を使うと、止めていた時間の長さで結果が変わるため。
2. **編集中も動くシステムの印**（FR-TIME-02 の「確認したいこと」の 1 と同じ）。
