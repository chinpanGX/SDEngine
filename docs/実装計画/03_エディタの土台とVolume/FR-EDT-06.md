# FR-EDT-06 Unity 風ダークテーマ

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md) §2）、D-EDT-08 の色の表、Q-EDT-09（AvalonDock の VS2013 Dark を土台にし、フォントは Inter と Noto Sans JP）、NFR-08（フォントの台帳）、[40_検証](../../仕様書/品質/40_検証.md) §3.6（UI 自動化）、[libraries](../../rules/libraries.md) から作った。

### 受け入れ条件（仕様書のまま）

1. テーマのリソース辞書の色が D-EDT-08 の表と完全一致する（C# の L1）。
2. テーマのファイル以外の XAML と C# に、色の直書き（`#RRGGBB` など）が無い（ファイルを検索するテスト）。
3. UI 自動化で、主要な部品（メニュー、パネル、入力欄、選択した行）の背景が、テーマのキーの色と一致する。

全体の印象の目視（L3）には残さない。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor | `Themes/DarkTheme.xaml` | リソース辞書 | D-EDT-08 の色を `Color` と `SolidColorBrush` のキーで持つ唯一のファイル。キー: `MenuBackground`（#2B2B2B）、`TabStripBackground`（#262626）、`PanelBackground`（#383838）、`ComponentHeaderBackground`（#3E3E3E）、`InputBackground`（#2A2A2A）、`BorderColor`（#1A1A1A。枠線と区切り）、`TextColor`（#D2D2D2）、`SubTextColor`（#A8A8A8。補助・無効）、`SelectionBackground`（#2C5D87）、`HoverBackground`（#4A4A4A）。本文の文字の大きさ（12〜13px）、入力欄の内側 4×3px、要素の間隔 6×4px、角丸 2px |
| Editor | `Themes/ControlStyles.xaml` | 暗黙のスタイル | `Menu`、`ToolBar`、`TextBox`、`ListBoxItem`（選択とホバー）、`StatusBar` などのスタイル。色は `DarkTheme.xaml` のキーだけを `DynamicResource` で使う |
| Editor | `Themes/AvalonDockTheme.xaml` | AvalonDock の上書き | `Vs2013DarkTheme` を土台にし、タブ列とパネルの色を `DarkTheme.xaml` のキーで上書きする（Q-EDT-09） |
| Editor | `App.xaml`（変える） | `Application.Resources` | 上の 3 つを読み込む。フォントは `Inter` を主にし、無い字を `Noto Sans JP` で出す（WPF のフォントの代替指定。Q-EDT-09） |
| Editor | `Fonts/`（同梱） | Inter、Noto Sans JP、ライセンスの文（SIL OFL 1.1） | フォントのファイルと OFL の文。台帳 `Assets/LICENSES.json` に載せる（NFR-08） |
| 設定 | `Directory.Packages.props`、`Editor.csproj`（変える） | `Dirkster.AvalonDock.Themes.VS2013` | AvalonDock と同じ 5.0.2。[libraries](../../rules/libraries.md) の C# の表にも足す（Q-EDT-09 で決まっているライブラリ） |

### 手順

1. `Tests/Editor.Tests/Theme/` の 2 つのテスト（下の 1、2）を先に書き、失敗を確かめる。
2. `DarkTheme.xaml` を作り、テスト 1 を通す。
3. `Dirkster.AvalonDock.Themes.VS2013` を足し（`Directory.Packages.props`、`Editor.csproj`、`libraries.md`、`Tests/Editor.Tests/ExternalLibrariesTests.cs` に 1 つ）、`AvalonDockTheme.xaml` と `ControlStyles.xaml` を作る。
4. FR-EDT-04、FR-EDT-05 で書いた XAML の色をキーに置き換え、テスト 2 を通す。
5. フォントを同梱し、台帳に載せる（同梱するファイルは「確認したいこと」の 3）。
6. UI 自動化（下の 3）を書く。背景の色の取り方は「確認したいこと」の 1。`Tests/Editor.UiTests/` と `FlaUI.UIA3` がまだ無ければ、ここで作り、[project-structure](../../project-structure.md) の §2 と `libraries.md` に足す（置き場と道具は [40_検証](../../仕様書/品質/40_検証.md) §3.6 の決定）。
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

// Tests/Editor.UiTests/ThemeUiTests.cs（受け入れ条件 3）
[Fact]
public void MainPartsUseThemeBackgrounds()
{
    using var editor = EditorApp.Launch();
    var window = editor.MainWindow;
    AssertBackground(window.FindFirstDescendant(cf => cf.ByAutomationId("MainMenu")), "#2B2B2B");
    AssertBackground(window.FindFirstDescendant(cf => cf.ByAutomationId("HierarchyPanel")), "#383838");
    AssertBackground(window.FindFirstDescendant(cf => cf.ByAutomationId("HierarchySearch")), "#2A2A2A");
    // 選択した行は、Hierarchy に行ができてから（FR-HIE-01）足す
}
```

- `ThemeFile.ReadColors` は `System.Xml.Linq` で `<Color x:Key="...">` を読む。期待値の表はテストのファイルにあるので、受け入れ条件 2 の検索の対象は `Editor/` の下だけにする（「確認したいこと」の 2）。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 色が D-EDT-08 と完全一致 | `ThemeColorTests`（C# の L1） | `Build/test-log.txt` の xUnit の結果 |
| 2. 色の直書きが無い | `NoHardcodedColorTests` | 同上 |
| 3. 主要な部品の背景 | `ThemeUiTests`（UI 自動化、L2）。選択した行は FR-HIE-01 のあとに足して確かめる | 同上 |
| （規約）C# の警告 0 | `RunTests.bat` の C# のビルド | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。
- 日本語の字が Noto Sans JP で出ていることは、スクリーンショットを証拠に残す（L3 の代わりにはしない）。

### 実装で確かめること

- WPF のフォントの代替指定（`FontFamily="./Fonts/#Inter, ./Fonts/#Noto Sans JP"`）で、同梱したフォントから日本語の字が出るか。
- `Vs2013DarkTheme` の上書きのキー名が、AvalonDock 5.0.2 で変わっていないか。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **受け入れ条件 3 の背景の色の取り方（docs の食い違い）。** UI オートメーション（UIA）は部品の背景の色を出さない。一方、[40_検証](../../仕様書/品質/40_検証.md) §3.6 は「画素の見た目は判定しない」。おすすめ: 部品の外枠の中で文字の無い 1 画素を取り、テーマの色と完全一致を見る（画像の比較ではなく、色の値の検査として扱う）。代わりの案は、部品の `AutomationProperties.ItemStatus` に背景のキー名を出す方法（見た目そのものは確かめられない）。
2. **受け入れ条件 2 の検索の範囲と、色の直書きの形。** おすすめ: 範囲は `Editor/` の下（テストは含めない）。形は `#` の 16 進（3、4、6、8 桁）、`Color.FromRgb` / `FromArgb`、`Colors.` / `Brushes.`、XAML の色の属性（`Background`、`Foreground`、`BorderBrush`、`Fill`、`Stroke`）に `{` で始まらない値を書いたもの。
3. **同梱するフォントのファイル。** おすすめ: Inter と Noto Sans JP の可変フォント（各 1 ファイル）。可変フォントが WPF で太さを選べなければ、Regular と Bold の 2 つずつにする。
