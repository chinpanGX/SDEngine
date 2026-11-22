# FR-EDT-05 メニュー・ツールバー・ステータスバー

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md) §2、S-01）、Q-EDT-06（CommunityToolkit.Mvvm）、Q-EDT-10、[csharp-editor](../../rules/csharp-editor.md) から作った。再生・一時停止・コマ送りと Time Scale は FR-TIME-01〜03（このまとまりで先に作る）の `PlaybackViewModel` をつなぐ。接続状態は FR-EDT-13 の `ConnectionStatusViewModel`、最新のログは FR-EDT-12 の `LogStore` を出す。

### 受け入れ条件（仕様書のまま）

1. メニューとボタンがコマンドにつながっていることを ViewModel テストで確かめる。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Shell/MenuItemViewModel.cs` | `SDEngine.Editor.Core.Shell.MenuItemViewModel` | 見出し、`ICommand`、ショートカットの表示（`InputGestureText`）、子の項目 |
| Editor.Core | `Shell/MainMenuViewModel.cs` | `MainMenuViewModel` | 最上位の 7 つ（File / Edit / Assets / GameObject / Component / Window / Help）。各メニューの項目は「確認したいこと」の 1 |
| Editor.Core | `Shell/ToolState.cs` | `ToolState`、`TransformTool`、`PivotMode`、`ToolSpace` | 今のツール（Hand / Move / Rotate / Scale）、Pivot / Center、Global / Local。変わったら `SetTool`（21 3.4 節のメッセージの一覧）をランタイムへ送る。ショートカット（FR-EDT-07）とギズモ（FR-SV-05）も同じものを使う |
| Editor.Core | `Shell/ToolbarViewModel.cs` | `ToolbarViewModel` | ツールの 4 つ、Pivot / Center、Global / Local の切替コマンド。再生、一時停止、コマ送りのコマンドと Time Scale の値（0〜4、既定 1）は FR-TIME-01〜03 の `PlaybackViewModel` をそのまま持つ |
| Editor.Core | `Shell/StatusBarViewModel.cs` | `StatusBarViewModel` | 最新のログ（FR-EDT-12 の `LogStore`）、接続状態（Connected / Connecting / Stopped。FR-EDT-13 の `ConnectionStatusViewModel` をそのまま持つ）、CPU / GPU 時間と Debug Layer の状態（ランタイムの `Stats` と `RuntimeReady`。受け取りは FR-EDT-03 の `RuntimeEventRouter`） |
| Editor.Core | `Shell/MainWindowViewModel.cs` | `MainWindowViewModel` | 上の 3 つをまとめ、`MainWindow` の `DataContext` にする |
| Editor | `MainWindow.xaml`（変える） | `Menu`、`ToolBar`、`StatusBar` | ViewModel に結ぶだけ。ツールバーに Layers ボタンは置かない（D-SCOPE-13）。ステータスバーの枠を FR-EDT-13 で先に置いたときは、それに残りの要素を足す |

- ViewModel は `CommunityToolkit.Mvvm` の `ObservableObject` と `RelayCommand` で書く。
- 後の要件で作るコマンド（Undo / Redo は FR-EDT-08、複製・削除・リネームは FR-HIE-04、保存は 05 の FR-EDT-09、Window メニューのパネルは FR-EDT-11）は、その要件でメニューにつなぎ、下のテストに 1 行足す。

### 手順

1. `ToolState` を作る。テストを先に書く（下の 1）。
2. `MenuItemViewModel`、`MainMenuViewModel` を作り、今あるコマンドをつなぐ（下の 2）。
3. `ToolbarViewModel` を作り、`PlaybackViewModel` を結ぶ（下の 3）。
4. `StatusBarViewModel` を作る（下の 4）。
5. `MainWindow.xaml` に `Menu`、`ToolBar`、`StatusBar` を置く。部品に `AutomationProperties.AutomationId` を付ける（FR-EDT-06 の UI 自動化と「確認したいこと」の 3 で使う）。
6. `Tests\RunTests.bat` を Debug と Release で通す。

### テストコード（`Tests/Editor.Tests/Shell/`）

```csharp
// Shell/ToolbarViewModelTests.cs
public sealed class ToolbarViewModelTests
{
    [Theory]
    [InlineData(TransformTool.Hand)]
    [InlineData(TransformTool.Move)]
    [InlineData(TransformTool.Rotate)]
    [InlineData(TransformTool.Scale)]
    public void ToolButtonChangesToolAndSendsSetTool(TransformTool tool)
    {
        var channel = new FakeRuntimeChannel();
        var toolbar = new ToolbarViewModel(new ToolState(channel), new PlaybackViewModel(_ => { }));
        toolbar.SelectToolCommand.Execute(tool);
        Assert.Equal(tool, toolbar.Tools.Current);
        Assert.Equal(tool.ToString(), channel.LastSent<SetTool>().Tool);
    }

    [Fact]
    public void PlayPauseAndStepButtonsSendPlayState()
    {
        var sent = new List<object>();
        var toolbar = new ToolbarViewModel(new ToolState(new FakeRuntimeChannel()), new PlaybackViewModel(sent.Add));
        toolbar.Playback.PlayCommand.Execute(null);
        toolbar.Playback.PauseCommand.Execute(null);
        toolbar.Playback.StepCommand.Execute(null);
        Assert.Equal(3, sent.OfType<SetPlayState>().Count());  // 中身の確かめは FR-TIME-01 のテスト
    }
}

// Shell/MainMenuViewModelTests.cs
[Fact]
public void TopLevelMenusAreTheSevenOfS01()
{
    var menu = MainMenuViewModel.Create(FakeServices.All());
    Assert.Equal(["File", "Edit", "Assets", "GameObject", "Component", "Window", "Help"],
                 menu.Items.Select(item => item.Header));
}

[Fact]
public void EveryLeafMenuItemHasACommandThatReachesItsService()
{
    var services = FakeServices.All();
    foreach (var leaf in MainMenuViewModel.Create(services).Leaves())
    {
        Assert.NotNull(leaf.Command);
        leaf.Command.Execute(null);
    }
    Assert.Equal(services.ExpectedCalls, services.Calls);  // 項目ごとに、つながるはずのサービスが呼ばれた
}

// Shell/StatusBarViewModelTests.cs
[Fact]
public void StatusBarShowsConnectionStateLatestLogAndTimes()
{
    var status = new StatusBarViewModel(new ConnectionStatusViewModel(fakeManager), fakeLogStore, fakeStats);
    fakeManager.Raise(ConnectionState.Connected);
    fakeLogStore.Add(LogLevel.Info, "Lit.hlsl compiled");
    fakeStats.Raise(cpuMs: 1.2, gpuMs: 3.1, debugLayerEnabled: true);
    Assert.Equal("Runtime: Connected", status.ConnectionText);
    Assert.Equal("Lit.hlsl compiled", status.LatestLog);
    Assert.Equal("GPU 3.10 ms", status.GpuText);
}
```

- `FakeRuntimeChannel` などの偽物は `Tests/Editor.Tests/Fakes/` に置き、ほかの要件のテストと共有する。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. メニューとボタンがコマンドにつながる | `ToolbarViewModelTests`、`MainMenuViewModelTests`、`StatusBarViewModelTests` | `Build/test-log.txt` の xUnit の結果 |
| （規約）C# の警告 0 | `RunTests.bat` の C# のビルド | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。
- 画面にメニュー、ツールバー、ステータスバーが S-01 の並びで出ることは、スクリーンショットを証拠に残す（L3 の代わりにはしない）。

### 実装で確かめること

- ViewModel テストは、XAML の結び付け（`Binding` の名前の誤り）までは確かめられない。WPF の結び付けのエラーが出力に出ないことを、起動して確かめる。
- Time Scale の数値欄の範囲（0〜4）を、欄の側で止めるか、FR-TIME-03 のコマンドの側で止めるかは、FR-TIME-03 の作業の計画に合わせる。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **各メニューの中の項目。** 仕様書は最上位の 7 つだけを決めている。おすすめ（Unity に合わせ、このまとまりで作るコマンドだけ）: File は Save（Ctrl+S。FR-EDT-09 ができるまでは無効）と Exit、Edit は Undo、Redo、Duplicate、Delete、Rename、Window は登録したパネルの一覧（FR-EDT-11）と Rendering Debugger を別ウィンドウで開く（Q-DBG-06）、Help は About。Assets、GameObject、Component は、FR-PRJ、FR-HIE-03、FR-INS-04 で項目を足す。
2. **ツールバーのアイコンの同梱の形。** アイコンは Material Symbols（Q-EDT-10）。おすすめ: フォントのファイル（Material Symbols Outlined）を `Editor/Editor/Fonts/` に置き、文字コードで出す。ライセンスの文を同梱し、台帳（`Assets/LICENSES.json`、NFR-08）に載せる。ボタンには名前のツールチップを付ける。
3. **XAML の結び付けを UI 自動化でも確かめるか。** おすすめ: FR-EDT-06 の UI 自動化と一緒に、メニューの 7 つとツールバーのボタンが AutomationId で見つかり、押すと有効・無効が変わることだけを確かめる（受け入れ条件には足さない）。
4. **Debug Layer の状態の出し方。** S-01 は「Debug Layer ON」。おすすめ: ON / OFF と、`Stats` のエラー数が 1 以上のときはその数を出す。
