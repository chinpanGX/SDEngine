# FR-EDT-05 メニュー・ツールバー・ステータスバー

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md) §2、S-01）、Q-EDT-06（CommunityToolkit.Mvvm）、Q-EDT-10（Material Symbols）、D-ENG-52（同梱のフォントとアイコンは `Editor/Editor/Fonts/`）、[csharp-editor](../../rules/csharp-editor.md) から作った。

表の順（D-PH-14）では、この要件は、再生・一時停止・コマ送りと Time Scale（FR-TIME-01〜03）、接続状態（FR-EDT-13）、ログ（FR-EDT-12）、`Stats` の受け取り（FR-EDT-03）、Undo（FR-EDT-08）、保存（FR-EDT-09）、複製・削除・リネーム（FR-HIE-04）、パネルの登録（FR-EDT-11）より前にある。そこで、メニュー、ツールバー、ステータスバーの ViewModel は、値とコマンドを受ける口（下の `IShellCommands`、`IPlaybackControls`、`StatusBarViewModel` の更新の関数）を持たせて作り、この要件では偽物で受け入れ条件を確かめる。本物は、それぞれの要件でつなぐ。

### 受け入れ条件（仕様書のまま）

1. メニューとボタンがコマンドにつながっていることを ViewModel テストで確かめる。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Shell/MenuItemViewModel.cs` | `SDEngine.Editor.Core.Shell.MenuItemViewModel` | 見出し、`ICommand`、ショートカットの表示（`InputGestureText`）、子の項目 |
| Editor.Core | `Shell/IShellCommands.cs` | `IShellCommands`、`UnavailableShellCommands` | メニューの行き先のコマンド（Save、Exit、Undo、Redo、Duplicate、Delete、Rename、Rendering Debugger を開く、About）。まだ作っていないコマンドは `UnavailableShellCommands` の、使えない（`CanExecute` が偽の）コマンドにしておき、作る要件で差し替える |
| Editor.Core | `Shell/MainMenuViewModel.cs` | `MainMenuViewModel` | 最上位の 7 つ（File / Edit / Assets / GameObject / Component / Window / Help）と中の項目（下の注） |
| Editor.Core | `Shell/ToolState.cs` | `ToolState`、`TransformTool`、`PivotMode`、`ToolSpace` | 今のツール（Hand / Move / Rotate / Scale）、Pivot / Center、Global / Local。変わったら `SetTool`（21 3.4 節のメッセージの一覧。notes C §3 の制御のコマンド。最新が勝つ）を `IRuntimeChannel` でランタイムへ送る。止まっているあいだは送らず、つないだら今の値を送り直す。ショートカット（FR-EDT-07）とギズモ（FR-SV-05）も同じものを使う |
| EditorLink | `Runtime/EditorLink/Protocol/Messages.h`（足す） | `SetTool`（cmd、`seq` 無し） | 本文は `{tool, pivot, space}`。`tool` は `Hand` / `Move` / `Rotate` / `Scale`、`pivot` は `Pivot` / `Center`、`space` は `Global` / `Local` の enum（`SDENGINE_ENUM`）。表で最初に送るこの要件で登録し、`Tools/sd.ps1 protocol`（FR-EDT-02。D-EDT-20）で生成物を書き直す。ランタイムの受け取り（ギズモの種類の切り替え）は FR-SV-05 で作る。それまでランタイムは、受けても何もしない（未知の命令にしないよう、FR-EDT-03 の命令の振り分けで無視する） |
| Editor.Core | `Protocol/IRuntimeChannel.cs`、`Protocol/RuntimeListenerChannel.cs` | `IRuntimeChannel`、`RuntimeListenerChannel` | ランタイムへの送信の窓口。`SendResult Send(Envelope)`、`bool IsConnected`、`event Action? Connected`、`event Action? Disconnected`、`event Action<Envelope>? MessageReceived`。本物の `RuntimeListenerChannel` は、FR-EDT-01 の `RuntimeListener`（実装済みで `sealed`。変えない）を包んで同じ名前のメンバへ渡す。ViewModel はこの窓口だけを受ける。テストの偽物 `FakeRuntimeChannel`（`Tests/Editor.Tests/Fakes/`）は `connected` の引数、`RaiseConnected()`、`Sent<T>()`、`LastSent<T>()` を持つ |
| Editor.Core | `Shell/IPlaybackControls.cs` | `IPlaybackControls`、`UnavailablePlaybackControls` | 再生、一時停止、コマ送りのコマンドと Time Scale の値（0〜4、既定 1）。FR-TIME-01〜03 の `PlaybackViewModel` がこの口を実装し、`MainWindowViewModel` で差し替える。それまでは使えないコマンドと値 1 |
| Editor.Core | `Shell/ToolbarViewModel.cs` | `ToolbarViewModel` | ツールの 4 つ、Pivot / Center、Global / Local の切替コマンドと、`IPlaybackControls` |
| Editor.Core | `Shell/StatusBarViewModel.cs` | `StatusBarViewModel` | 最新のログ（`SetLatestLog(level, message)`。FR-EDT-12 が `LogStore.Latest` からつなぐ）、接続状態（`SetConnectionText(text)`。FR-EDT-13 の `ConnectionStatusViewModel` からつなぐ。既定は `Runtime: Stopped`）、CPU / GPU 時間と Debug Layer の状態（`SetStats(cpuMs, gpuMs, debugLayerEnabled, debugLayerErrorCount)`。`Stats` と `RuntimeReady` の受け取り（FR-EDT-03 の `RuntimeEventRouter`）からつなぐ） |
| Editor.Core | `Shell/MainWindowViewModel.cs` | `MainWindowViewModel` | 上の 3 つをまとめ、`MainWindow` の `DataContext` にする |
| Editor | `MainWindow.xaml`（変える） | `Menu`、`ToolBar`、`StatusBar` | ViewModel に結ぶだけ。ツールバーに Layers ボタンは置かない（D-SCOPE-13）。部品に `AutomationProperties.AutomationId` を付ける |
| Editor | `Fonts/MaterialSymbolsOutlined.ttf`、ライセンスの文 | — | ツールバーのアイコン（Q-EDT-10）。文字コードで出し、ボタンには名前のツールチップを付ける。台帳 `Assets/LICENSES.json` に載せる（NFR-08） |

- ViewModel は `CommunityToolkit.Mvvm` の `ObservableObject` と `RelayCommand` で書く。
- メニューの中の項目（Unity に合わせ、このまとまりで作るコマンドだけ）: File は Save（Ctrl+S。この要件では使えない状態で置き、Volume Profile の保存と読み込み（FR-VOL-02）が未保存のアセットを書くコマンドをつなぎ、シーンの保存と読み込み（FR-EDT-09）がシーンも書く `SaveService` に替える）と Exit、Edit は Undo、Redo（FR-EDT-08）、Duplicate、Delete、Rename（FR-HIE-04）、Window は登録したパネルの一覧（FR-EDT-11）と Rendering Debugger を別ウィンドウで開く（Q-DBG-06。FR-DBG-01）、Help は About。Assets、GameObject、Component は、FR-PRJ、FR-HIE-03、FR-INS-04 で項目を足す。
- Debug Layer の状態は、`Debug Layer ON` / `Debug Layer OFF` と、`Stats` のエラー数が 1 以上のときは `Debug Layer ON (3 errors)` のようにその数を出す。
- 後の要件でコマンドを差し替えたら、その要件で下のテストに 1 行足す。

### 手順

1. `IRuntimeChannel`、`RuntimeListenerChannel`、`FakeRuntimeChannel` と、C++ の `SetTool` の登録を作り、生成物を書き直す。`ToolState` を作る。テストを先に書く（下の 1）。
2. `IPlaybackControls` と `ToolbarViewModel` を作る（下の 2）。
3. `MenuItemViewModel`、`IShellCommands`、`MainMenuViewModel` を作る（下の 3、4）。
4. `StatusBarViewModel` を作る（下の 5）。
5. `MainWindow.xaml` に `Menu`、`ToolBar`、`StatusBar` を置き、アイコンのフォントを同梱して台帳に載せる。
6. UI 自動化（下の 6）を書く（受け入れ条件には足さない。XAML の結び付けの確認）。
7. `Tests\RunTests.bat` を Debug と Release で通す。

### テストコード

```csharp
// Tests/Editor.Tests/Shell/ToolbarViewModelTests.cs
public sealed class ToolbarViewModelTests
{
    [Theory]
    [InlineData(TransformTool.Hand)]
    [InlineData(TransformTool.Move)]
    [InlineData(TransformTool.Rotate)]
    [InlineData(TransformTool.Scale)]
    public void ToolButtonChangesToolAndSendsSetTool(TransformTool tool)  // 1
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var toolbar = new ToolbarViewModel(new ToolState(channel), new FakePlaybackControls());
        toolbar.SelectToolCommand.Execute(tool);
        Assert.Equal(tool, toolbar.Tools.Current);
        Assert.Equal(tool.ToString(), channel.LastSent<SetTool>().Tool.ToString());   // 生成された enum
    }

    [Fact]
    public void PlayPauseStepButtonsCallThePlaybackControls()  // 2（本物の確かめは FR-TIME-01 のテスト）
    {
        var playback = new FakePlaybackControls();
        var toolbar = new ToolbarViewModel(new ToolState(new FakeRuntimeChannel()), playback);
        toolbar.Playback.PlayCommand.Execute(null);
        toolbar.Playback.PauseCommand.Execute(null);
        toolbar.Playback.StepCommand.Execute(null);
        Assert.Equal(["Play", "Pause", "Step"], playback.Calls);
    }
}

// Tests/Editor.Tests/Shell/MainMenuViewModelTests.cs
[Fact]
public void TopLevelMenusAreTheSevenOfS01()  // 3
{
    var menu = MainMenuViewModel.Create(new FakeShellCommands());
    Assert.Equal(["File", "Edit", "Assets", "GameObject", "Component", "Window", "Help"],
                 menu.Items.Select(item => item.Header));
}

[Fact]
public void EveryLeafMenuItemHasACommandThatReachesItsService()  // 4
{
    var commands = new FakeShellCommands();
    foreach (var leaf in MainMenuViewModel.Create(commands).Leaves())
    {
        Assert.NotNull(leaf.Command);
        leaf.Command.Execute(null);
    }
    Assert.Equal(commands.ExpectedCalls, commands.Calls);  // 項目ごとに、つながるはずのコマンドが呼ばれた
}

// Tests/Editor.Tests/Shell/StatusBarViewModelTests.cs
[Fact]
public void StatusBarShowsConnectionLatestLogTimesAndDebugLayer()  // 5
{
    var status = new StatusBarViewModel();
    status.SetConnectionText("Runtime: Connected");
    status.SetLatestLog("Info", "Lit.hlsl compiled");
    status.SetStats(cpuMs: 1.2, gpuMs: 3.1, debugLayerEnabled: true, debugLayerErrorCount: 3);
    Assert.Equal("Runtime: Connected", status.ConnectionText);
    Assert.Equal("Lit.hlsl compiled", status.LatestLog);
    Assert.Equal("GPU 3.10 ms", status.GpuText);
    Assert.Equal("Debug Layer ON (3 errors)", status.DebugLayerText);
}

// Tests/Editor.UiTests/Shell/MainWindowUiTests.cs（6。受け入れ条件には足さない）
// 7 つのメニューとツールバーのボタンが AutomationId で見つかる。Move のボタンを押すと、Move だけが選ばれた状態になる。
```

- `FakeRuntimeChannel`、`FakeShellCommands`、`FakePlaybackControls` などの偽物は `Tests/Editor.Tests/Fakes/` に置き、ほかの要件のテストと共有する。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. メニューとボタンがコマンドにつながる | `ToolbarViewModelTests`、`MainMenuViewModelTests`、`StatusBarViewModelTests`（口の先は偽物）。本物をつないだ所は、つないだ要件で同じテストに行を足して確かめる | `Build/test-log.txt` の xUnit の結果 |
| （補助）XAML の結び付け | `MainWindowUiTests`（L2） | `Build/test-results.txt` の UI 自動化の行 |
| （規約）C# の警告 0 | `RunTests.bat` の C# のビルド | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。
- 画面にメニュー、ツールバー、ステータスバーが S-01 の並びで出ることは、スクリーンショットを証拠に残す（L3 の代わりにはしない）。

### 実装で確かめること

- WPF の結び付けのエラー（`Binding` の名前の誤り）が出力に出ないことを、起動して確かめる。
- Time Scale の数値欄の範囲（0〜4）を、欄の側で止めるか、FR-TIME-03 のコマンドの側で止めるかは、FR-TIME-03 の作業の計画に合わせる。
- 可変でない Material Symbols のフォントで、WPF の `FontFamily` から字が出るか。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. メニューの中の項目は、Unity に合わせ、このまとまりで作るコマンドだけ: File は Save（FR-VOL-02 ができるまでは使えない。2026-11-23 に改めた。下の「決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）」の 1）と Exit、Edit は Undo、Redo、Duplicate、Delete、Rename、Window は登録したパネルの一覧（FR-EDT-11）と Rendering Debugger を別ウィンドウで開く（Q-DBG-06）、Help は About。Assets、GameObject、Component は、FR-PRJ、FR-HIE-03、FR-INS-04 で項目を足す。
2. ツールバーのアイコンは、Material Symbols Outlined のフォントを `Editor/Editor/Fonts/` に置き（D-ENG-52）、文字コードで出す。ライセンスの文を同梱し、台帳（`Assets/LICENSES.json`、NFR-08）に載せる。ボタンには名前のツールチップを付ける。
3. XAML の結び付けは、UI 自動化で、メニューの 7 つとツールバーのボタンが AutomationId で見つかり、押すと選ばれた状態が変わることだけを確かめる（受け入れ条件には足さない）。
4. Debug Layer の状態は ON / OFF と、`Stats` のエラー数が 1 以上のときはその数を出す。

### 決めたこと（2026-11-23。食い違いの直し。D-PH-15）

1. `SetTool` は notes C §3 の一覧（N-21-01 で採用）にある制御のコマンドで、表で最初に送るこの要件で C++ に登録し、生成物を書き直す。本文は `{tool, pivot, space}` の enum。ランタイムの受け取りは FR-SV-05。
2. 送信の窓口 `IRuntimeChannel` をこの要件で作る。実装済みの `RuntimeListener` は `sealed` で変えないので、本物は包むだけの `RuntimeListenerChannel` にし、テストは `FakeRuntimeChannel` で行う。ほかの要件（FR-EDT-03、FR-EDT-08、FR-SV-03、FR-SV-06、FR-PLC-04 など）の送信も、この窓口と偽物を使う。
3. ステータスバーの `SetStats` は、FR-EDT-03 の `StatsHandler` がつなぐ（`Stats` の送信も FR-EDT-03）。Display Stats（FR-DBG-02）は値の元を替えるだけ。

### 決めたこと（2026-11-23。おすすめの案で決めた。D-PH-37）

1. File の Save の使えるようになる時点: この要件では使えない状態で置く。表で後ろの Volume Profile の保存と読み込み（FR-VOL-02）が、`DirtyAssetTracker.SaveAllCommand`（未保存のアセットをすべて書く）を Save につなぎ、そこから使える。シーンの保存と読み込み（FR-EDT-09）が、シーンと未保存のアセットを一緒に書く `SaveService` に替える。Ctrl+S のキーは Unity 互換のショートカット（FR-EDT-07）。前の「FR-EDT-09 ができるまでは使えない」は、FR-VOL-02 の作業の計画と食い違っていたので改めた。impl/03 の実装（FR-VOL-02 は ab2a1c1、FR-EDT-09 は 8724ea2）と同じ。
