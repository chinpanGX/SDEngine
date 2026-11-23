# FR-EDT-06 Unity 風ダークテーマ

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md) §2）、D-EDT-08 の色の表、Q-EDT-09（AvalonDock の VS2013 Dark を土台にし、フォントは Noto Sans JP だけ。D-ENG-72 で Inter をやめた）、D-ENG-72、D-ENG-73（同梱するフォントのファイル）、D-EDT-17 の (1)（受け入れ条件 3 は画素ではなく WPF のブラシの解決で確かめる）、D-ENG-52（フォントは `Editor/Editor/Fonts/`）、D-ENG-56（AvalonDock のテーマのライブラリ）、D-TST-09、NFR-08（フォントの台帳。形は D-AST-12）、[libraries](../../rules/libraries.md) から作った。

### 受け入れ条件（仕様書のまま）

1. テーマのリソース辞書の色が D-EDT-08 の表と完全一致する（C# の L1）。
2. テーマのファイル以外の XAML と C# に、色の直書き（`#RRGGBB` など）が無い（ファイルを検索するテスト）。
3. 主要な部品（メニュー、パネル、入力欄、選択した行）の背景が、テーマのキーのブラシに解決される。画素ではなく、テストのプロセスの中で WPF の部品の背景のブラシを調べて確かめる（[40_検証](../../仕様書/品質/40_検証.md) §3.6 は画素を判定しない。D-EDT-17）。

全体の印象の目視（L3）には残さない。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor | `Themes/DarkTheme.xaml` | リソース辞書 | D-EDT-08 の色を `Color` と `SolidColorBrush` のキーで持つ唯一のファイル。キー: `MenuBackground`（#2B2B2B）、`TabStripBackground`（#262626）、`PanelBackground`（#383838）、`ComponentHeaderBackground`（#3E3E3E）、`InputBackground`（#2A2A2A）、`BorderColor`（#1A1A1A。枠線と区切り）、`TextColor`（#D2D2D2）、`SubTextColor`（#A8A8A8。補助・無効）、`SelectionBackground`（#2C5D87）、`HoverBackground`（#4A4A4A）。ブラシは `<Color>Brush` の名前（`PanelBackgroundBrush` など）。本文の文字の大きさ（12〜13px）、入力欄の内側 4×3px、要素の間隔 6×4px、角丸 2px |
| Editor | `Themes/ControlStyles.xaml` | 暗黙のスタイル | `Menu`、`ToolBar`、`TextBox`、`ListBoxItem` と `TreeViewItem`（選択とホバー）、`StatusBar` などのスタイル。色は `DarkTheme.xaml` のキーだけを `DynamicResource` で使う |
| Editor | `Themes/AvalonDockTheme.xaml` | AvalonDock の上書き | `Vs2013DarkTheme` を土台にし、タブ列とパネルの色を `DarkTheme.xaml` のキーで上書きする（Q-EDT-09） |
| Editor | `Themes/ThemeResources.cs` | `ThemeResources.Load(ResourceDictionary target)` | 上の 3 つを読み込む。`App.xaml` と、受け入れ条件 3 のテストが同じ関数を呼ぶ |
| Editor | `App.xaml`（変える） | `Application.Resources` | `ThemeResources` で読み込む。フォントは `Noto Sans JP` だけを使う（英数字も日本語も。Q-EDT-09、D-ENG-72） |
| Editor | `Fonts/`（同梱） | `NotoSansJP-Regular.ttf`、`NotoSansJP-Bold.ttf`、`NotoSansJP-OFL.txt`（SIL OFL 1.1） | 元は利用者が用意した `docs/1次情報/Noto_Sans_JP.zip`（Git に入れない。D-ENG-73）の `static/NotoSansJP-Regular.ttf`、`static/NotoSansJP-Bold.ttf`、`OFL.txt`。可変フォントは同梱しない（D-ENG-72）。台帳 `Assets/LICENSES.json` に D-AST-12 の形で載せる（`checkedOn` と `checkedBy` は空。NFR-08） |
| 設定 | `Directory.Packages.props`、`Editor.csproj`（変える） | `Dirkster.AvalonDock.Themes.VS2013` | AvalonDock と同じ 5.0.2。[libraries](../../rules/libraries.md) の C# の表に版を書く（D-ENG-56 の「入れる予定」の表にあれば、そこから移す） |
| Editor.Windows.Tests | `Tests/Editor.Windows.Tests/Theme/ThemeBrushTests.cs` | — | 受け入れ条件 3。テストのプロセスの中で WPF の部品を作り、背景のブラシを調べる（下のテスト 3）。置き場所は、ドッキングとレイアウトの復元（FR-EDT-04）で作ってある `Tests/Editor.Windows.Tests/`（`UseWPF`、`Editor` のプロジェクトを参照、`RunTests.bat` の「L1 Windows C# tests」の行）。STA のスレッドは、そこにある `StaTest.Run` で作る（パッケージは足さない）。`Tests/Editor.UiTests/` は WPF を参照しない（Editor.exe をプロセスとして起動するだけ）ので置かない |

- 色の直書きを探す範囲は `Editor/` の下（テストは含めない。期待値の表はテストにあるため）。探す形は、`#` の 16 進（3、4、6、8 桁）、`Color.FromRgb` / `FromArgb`、`Colors.` / `Brushes.`、XAML の色の属性（`Background`、`Foreground`、`BorderBrush`、`Fill`、`Stroke`）に `{` で始まらない値を書いたもの。

### 手順

1. `Tests/Editor.Tests/Theme/` の 2 つのテスト（下の 1、2）を先に書き、失敗を確かめる。
2. `DarkTheme.xaml` を作り、テスト 1 を通す。
3. `Dirkster.AvalonDock.Themes.VS2013` を足し（`Directory.Packages.props`、`Editor.csproj`、`Tests/Editor.Windows.Tests/Editor.Windows.Tests.csproj`、`libraries.md`、WPF のライブラリなので `Tests/Editor.Windows.Tests/ExternalLibrariesTests.cs` に 1 つ。AvalonDock と同じ置き場所）、`AvalonDockTheme.xaml`、`ControlStyles.xaml`、`ThemeResources` を作る。
4. FR-EDT-04、FR-EDT-05 で書いた XAML の色をキーに置き換え、テスト 2 を通す。
5. フォント（Noto Sans JP の Regular と Bold、OFL）を同梱し、台帳に載せる。
6. `ThemeBrushTests`（下の 3）を `Tests/Editor.Windows.Tests/Theme/` に書く。プロジェクトは FR-EDT-04 で作ったものを使う。
7. `Tests\RunTests.bat` を Debug と Release で通す。

### テストコード

```csharp
// Tests/Editor.Tests/Theme/ThemeColorTests.cs（受け入れ条件 1。XAML を XML として読む。WPF は使わない）
public sealed class ThemeColorTests
{
    public static TheoryData<string, string> D_EDT_08 => new()
    {
        { "MenuBackground", "#2B2B2B" }, { "TabStripBackground", "#262626" },
        { "PanelBackground", "#383838" }, { "ComponentHeaderBackground", "#3E3E3E" },
        { "InputBackground", "#2A2A2A" }, { "BorderColor", "#1A1A1A" },
        { "TextColor", "#D2D2D2" }, { "SubTextColor", "#A8A8A8" },
        { "SelectionBackground", "#2C5D87" }, { "HoverBackground", "#4A4A4A" },
    };

    [Theory]
    [MemberData(nameof(D_EDT_08))]
    public void ThemeColorMatchesTheDecision(string key, string expected)
    {
        var colors = ThemeFile.ReadColors(TestPaths.DarkThemeXaml);
        Assert.Equal(expected, colors[key], ignoreCase: true);
    }

    [Theory]
    [InlineData("TextColor")]
    [InlineData("SubTextColor")]
    public void TextOnPanelHasContrastOfAtLeast4_5(string key)  // D-EDT-08 の表の「コントラスト 4.5:1 以上」
    {
        var colors = ThemeFile.ReadColors(TestPaths.DarkThemeXaml);
        Assert.True(Contrast.Ratio(colors[key], colors["PanelBackground"]) >= 4.5);
    }
}

// Tests/Editor.Tests/Theme/NoHardcodedColorTests.cs（受け入れ条件 2）
[Fact]
public void NoColorLiteralsOutsideTheThemeFile()
{
    var offenders = SourceFiles.Under(TestPaths.EditorSourceRoot, "*.xaml", "*.cs")
        .Where(path => !path.EndsWith("DarkTheme.xaml", StringComparison.Ordinal))
        .SelectMany(path => ColorLiteralFinder.Find(path))   // 行番号と文字列
        .ToList();
    Assert.Empty(offenders);
}

// Tests/Editor.Windows.Tests/Theme/ThemeBrushTests.cs（受け入れ条件 3。テストのプロセスの中の WPF。画素は見ない）
[Fact]
public void MainPartsResolveToThemeBrushes() => StaTest.Run(() =>   // FR-EDT-04 の StaTest（STA のスレッドで動かす）
{
    var resources = new ResourceDictionary();
    ThemeResources.Load(resources);
    var window = TestWindows.Create(resources);   // Menu、パネルの Border、TextBox、選択した ListBoxItem と TreeViewItem を置き、レイアウトを済ませる
    AssertBrush(window.Find<Menu>("MainMenu").Background, resources, "MenuBackgroundBrush");
    AssertBrush(window.Find<Border>("PanelRoot").Background, resources, "PanelBackgroundBrush");
    AssertBrush(window.Find<TextBox>("SearchBox").Background, resources, "InputBackgroundBrush");
    AssertBrush(window.SelectedContainer<ListBoxItem>().Background, resources, "SelectionBackgroundBrush");
    AssertBrush(window.SelectedContainer<TreeViewItem>().Background, resources, "SelectionBackgroundBrush");
});
// AssertBrush: 実際の背景が SolidColorBrush で、色がテーマのキーのブラシの色と一致することを確かめる
```

- `ThemeFile.ReadColors` は `System.Xml.Linq` で `<Color x:Key="...">` を読む。
- 選択した行は、テストの中で作った `ListBox` と `TreeView` の項目を選んで確かめる（Hierarchy の画面を待たない）。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 色が D-EDT-08 と完全一致 | `ThemeColorTests`（C# の L1） | `Build/test-log.txt` の xUnit の結果 |
| 2. 色の直書きが無い | `NoHardcodedColorTests` | 同上 |
| 3. 主要な部品の背景がテーマのブラシ | `ThemeBrushTests`（`Tests/Editor.Windows.Tests/`。テストのプロセスの中の WPF。D-EDT-17） | `Build/test-results.txt` の「L1 Windows C# tests (xUnit)」の行、`Build/test-log.txt` |
| （規約）C# の警告 0 | `RunTests.bat` の C# のビルド | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。
- 日本語の字が Noto Sans JP で出ていることは、スクリーンショットを証拠に残す（L3 の代わりにはしない）。

### 実装で確かめること

- 同梱したフォント（`FontFamily="./Fonts/#Noto Sans JP"`）で、英数字と日本語の字が出るか。Regular と Bold の 2 ファイルから、WPF が `FontWeight` で太さを選べるか。
- `Vs2013DarkTheme` の上書きのキー名が、AvalonDock 5.0.2 で変わっていないか。
- `StaTest.Run` の中で `Window` を作ってレイアウトを済ませ、選択した `ListBoxItem` と `TreeViewItem` のコンテナを取れるか（取れなければ `Dispatcher` を回してから取る）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 受け入れ条件 3 の背景は、画素ではなく、テストのプロセスの中で WPF の部品の背景がテーマのキーのブラシに解決されることで確かめる（D-EDT-17 の (1) に従う。おすすめの「1 画素を取る」案は使わない）。
2. 受け入れ条件 2 の検索の範囲は `Editor/` の下（テストは含めない）。形は `#` の 16 進（3、4、6、8 桁）、`Color.FromRgb` / `FromArgb`、`Colors.` / `Brushes.`、XAML の色の属性に `{` で始まらない値を書いたもの。
3. 同梱するフォントは、Noto Sans JP の Regular と Bold の固定フォント（2 ファイル）と OFL。Inter と可変フォントは使わない（2026-11-23。D-ENG-72 で置き換えた）。
4. 受け入れ条件 3 のテストの置き場所（2026-11-23。実装済みのコードに合わせた）: `Tests/Editor.UiTests/` は WPF を参照せず、`[StaFact]` のパッケージも無い。テストのプロセスの中で WPF を動かすテストは、FR-EDT-04 で作った `Tests/Editor.Windows.Tests/`（`UseWPF`、`Editor` を参照、`StaTest.Run`）にあるので、そこに置く。パッケージは足さない。
