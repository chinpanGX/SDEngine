# FR-EDT-18 再生中の色づけとボタンの色

| 項目 | 内容 |
|---|---|
| まとまり | [16 エディタの見た目の直し](../16_エディタの見た目の直し.md) |
| 仕様書 | [22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md)）、D-EDT-47 (2)(3)、D-EDT-48 (2)(8)(9)、D-EDT-08（色の表）、D-EDT-17（画素ではなく WPF のブラシの解決で確かめる）、「メニュー・ツールバー・ステータスバー」（FR-EDT-05）の再生のボタンから作った。

### 先に要るもの

- 「ツリーの展開の矢印の背景」（FR-EDT-19）と「Project のアイコンの大きさ」（FR-PRJ-08）。同じ単位 16-C で先に作る（テーマの辞書が重なる）。

### 受け入れ条件（仕様書のまま）

1. ViewModel テスト（C# の L1）: 再生の状態（停止、再生、一時停止）ごとに、色を重ねるかどうかと、再生ボタンと一時停止ボタンを塗るかどうかが、要件のとおりになる。
2. テストのプロセスの中で WPF の部品を調べるテスト（L1。D-EDT-17 と同じく画素は見ない）: 再生中は、メインウィンドウと浮いたパネルの色を重ねる層が表示され、その色がテーマの Playmode tint（黒、不透明度 20 %。`#CCCCCC` の乗算と同じ結果）に解決される。停止中は表示されない。モーダルのダイアログには層が無い。
3. UI 自動化（FlaUI。本物の入力は使わない）: 再生ボタン（AutomationId `Playback.Play`）を Invoke パターンで押すと、再生ボタンの背景がテーマの `SelectionBackground`（`#2C5D87`）に変わり、一時停止ボタン（`Playback.Pause`）を押すと、一時停止ボタンが同じ青になり再生ボタンは元に戻る。停止で両方が元に戻る。

### 今の形（2026-12-05 に調べた）

- 再生、一時停止、コマ送りのボタンは `Editor/Editor/MainWindow.xaml` の 108〜119 行目。スタイルは同じファイルの `ToolButton`（35 行目。`ToolBar.ButtonStyleKey` を `BasedOn`）。
- 再生の状態は `Editor/Editor.Core/Playback/PlaybackViewModel.cs` の `State`（`"stopped"`、`"playing"`、`"paused"`）。ランタイムの `PlayStateChanged` で変わる。
- テーマの青は `DarkTheme.xaml` の `SelectionBackground`（`#2C5D87`）だけ。`ThemedToggleButton` の `IsChecked` がこの青を使う。
- Scene View と Game View は `HwndHost`（`Editor/Editor/SceneView/RuntimeViewHost.cs`）で、ランタイムが描く子ウィンドウ。WPF の層は HWND の上に描けない（エアスペースの問題）。WPF で重ねる層は、この 2 つのビューの中を覆わない。2 つのビューの色づけは「Scene View と Game View の再生中の色づけ」（FR-EDT-20）でランタイムが行う（D-EDT-48 (1)）。
- `#CCCCCC` の乗算は、各色を 0.8 倍にすることと同じ。WPF の部品の上では、黒を不透明度 20 % で重ねる層で同じ結果になる。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Playback/PlaybackViewModel.cs`（変える） | `IsPlayTintVisible`、`IsPlayHighlighted`、`IsPauseHighlighted`（bool） | `State` から決める。停止で全部 false。再生で `IsPlayTintVisible` と `IsPlayHighlighted`。一時停止で `IsPlayTintVisible` と `IsPauseHighlighted`。`State` が変わったら通知する |
| Editor | `MainWindow.xaml`（変える） | 色を重ねる層、`ToolButton` のトリガ | ウィンドウの中身の一番上に、入力を通す（`IsHitTestVisible="False"`）層を置き、`IsPlayTintVisible` で出す。浮いたパネル（AvalonDock の浮いたウィンドウ）にも同じ層を置き、モーダルのダイアログには置かない（D-EDT-48 (9)）。再生と一時停止のボタンは、`IsPlayHighlighted`、`IsPauseHighlighted` のトリガで背景を `SelectionBackground`（`#2C5D87`）にする（D-EDT-48 (2)。新しい色は足さない） |
| Editor | `Themes/DarkTheme.xaml`（変える） | `PlaymodeTint` のブラシ | `#CCCCCC` の乗算にあたる色（黒、不透明度 20 %）。テーマのファイルに「Playmode tint」として置く（D-EDT-48 (8)。D-EDT-08 の表の「再生中の色づけ（Playmode tint）」の行。「Unity 風ダークテーマ」FR-EDT-06 の、テーマ以外に色を直書きしない条件のため） |
| Editor.Tests | `Tests/Editor.Tests/Playback/PlayTintTests.cs`（新規） | — | 受け入れ条件 1 |
| Editor.Windows.Tests | `Tests/Editor.Windows.Tests/Theme/PlayTintBrushTests.cs`（新規） | — | 受け入れ条件 2 |
| Editor.UiTests | `Tests/Editor.UiTests/Playback/PlayButtonColorUiTests.cs`（新規） | — | 受け入れ条件 3 |

- 色を重ねる層は、ボタン、ドラッグ＆ドロップ、ショートカットを止めない（`IsHitTestVisible="False"`）。既存の Playback と Project の UI 自動化を回して確かめる。

### 手順

1. テスト 1、2、3 を先に書き、失敗を確かめる。
2. `PlaybackViewModel` に 3 つのプロパティを足し、テスト 1 を通す。
3. `MainWindow.xaml` に層とボタンのトリガを足し、テスト 2、3 を通す。
4. 既存の `--filter "FullyQualifiedName~Playback"`（Editor.Tests と Editor.UiTests）と `--filter "FullyQualifiedName~Theme"` を回す。

### テストコード

```csharp
// Tests/Editor.Tests/Playback/PlayTintTests.cs（受け入れ条件 1）
[Theory]
[InlineData("stopped", false, false, false)]
[InlineData("playing", true, true, false)]
[InlineData("paused", true, false, true)]
public void StateDecidesTintAndButtonHighlight(string state, bool tint, bool play, bool pause)
{
    var vm = PlaybackTestFactory.Create();          // 既存の PlaybackViewModelTests の作り方に合わせる
    vm.SimulatePlayStateChanged(state);             // ランタイムの PlayStateChanged を流す既存の手助け
    Assert.Equal(tint, vm.IsPlayTintVisible);
    Assert.Equal(play, vm.IsPlayHighlighted);
    Assert.Equal(pause, vm.IsPauseHighlighted);
}

// Tests/Editor.Windows.Tests/Theme/PlayTintBrushTests.cs（受け入れ条件 2。画素は見ない）
[Fact]
public void TintLayerMultipliesByCCCCCCWhilePlaying() => StaTest.Run(() =>
{
    var resources = ThemeBrushTests.EnsureApplication();
    var tint = FindTintLayer(HostMainWindowContent(state: "playing"));
    Assert.Equal(Visibility.Visible, tint.Visibility);
    foreach (var c in new[] { Colors.White, Color.FromRgb(0x38, 0x38, 0x38), Color.FromRgb(0x2C, 0x5D, 0x87) })
    {
        var blended = AlphaBlend(c, BrushColor(tint.Background));   // 層を重ねた色
        AssertMultiplyBy(c, 0xCC, blended, tolerance: 1);           // 各色の 0.8 倍と 1/255 以内
    }
    Assert.Equal(Visibility.Collapsed, FindTintLayer(HostMainWindowContent(state: "stopped")).Visibility);
    Assert.Same(resources["PlaymodeTint"], tint.Background);          // テーマの Playmode tint に解決される
    Assert.Equal(Visibility.Visible, FindTintLayer(HostFloatingPanel(state: "playing")).Visibility);
    Assert.Null(FindTintLayerOrNull(HostModalDialog(state: "playing")));   // モーダルのダイアログには重ねない
});

// Tests/Editor.UiTests/Playback/PlayButtonColorUiTests.cs（受け入れ条件 3。本物の入力は使わない）
[Fact]
public void PlayAndPauseButtonsTurnBlue()
{
    using var editor = EditorApp.LaunchConnected();                 // 既存の PlayStop の起動の手助け
    editor.FindById("Playback.Play").Patterns.Invoke.Pattern.Invoke();
    WaitUntil(() => IsHighlighted(editor, "Playback.Play"));        // ItemStatus などで出す塗りの印を読む
    editor.FindById("Playback.Pause").Patterns.Invoke.Pattern.Invoke();
    WaitUntil(() => IsHighlighted(editor, "Playback.Pause") && !IsHighlighted(editor, "Playback.Play"));
    editor.FindById("Playback.Play").Patterns.Invoke.Pattern.Invoke();   // 停止（再生中の Play は停止）
    WaitUntil(() => !IsHighlighted(editor, "Playback.Play") && !IsHighlighted(editor, "Playback.Pause"));
}
```

- UI 自動化からはブラシを直接読めない。ボタンの塗りを UI Automation の値（`AutomationProperties.ItemStatus` など）にも出し、それを読む。ブラシがテーマの青に解決されることは、テスト 2 と同じ形の Windows のテストで足して確かめる。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 状態ごとの色づけとボタン | `dotnet test Tests/Editor.Tests/Editor.Tests.csproj --filter "FullyQualifiedName~PlayTint"` | テストの結果の行 |
| 2. 色を重ねる層 | `dotnet test Tests/Editor.Windows.Tests/Editor.Windows.Tests.csproj --filter "FullyQualifiedName~PlayTint"` | テストの結果の行 |
| 3. ボタンの青 | `dotnet test Tests/Editor.UiTests/Editor.UiTests.csproj --filter "FullyQualifiedName~PlayButtonColor"` | テストの結果の行 |
| （規約）既存の再生とテーマのテスト | `--filter "FullyQualifiedName~Playback"`、`--filter "FullyQualifiedName~Theme"` | テストの結果の行 |
| （規約）C# の警告 0 | `pwsh -NoProfile -File Tools/sd.ps1 build -Project Editor` | 結果の 1 行 |

- 停止、再生、一時停止のスクリーンショットを証拠に残す。利用者がまとまりのマージ後に見る。

### 実装で確かめること

- `MainWindow` の中身をテストの中に置けるか。置けなければ、層とボタンを持つ部分を UserControl に分けてテストする。
- 浮いたパネル（AvalonDock の浮いたウィンドウ）に層を置く場所。浮いたウィンドウのテンプレートか、パネルの中身の一番上か。AvalonDock のポップアップ（ドロップダウンなど）は、浮いたパネルに含めず、層を置かなくてよい。

### 確認したいこと

- 無い（D-EDT-48 で決めた）。
