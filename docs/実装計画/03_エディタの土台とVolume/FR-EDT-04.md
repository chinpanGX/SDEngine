# FR-EDT-04 ドッキングとレイアウトの復元

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md) §2、S-01）、D-EDT-07、D-EDT-08、[csharp-editor](../../rules/csharp-editor.md)、[40_検証](../../仕様書/品質/40_検証.md) §3.6 から作った。AvalonDock（`Dirkster.AvalonDock` 5.0.2）は導入済み。パネルの中身はそれぞれの要件で作り、この要件では 7 つのパネルの入れ物と配置だけを作る。

### 受け入れ条件（仕様書のまま）

1. 配置の保存と復元の往復テスト（機械判定）。
2. 既定レイアウトが S-01 と同じ配置: AvalonDock のレイアウトを保存した XML（またはレイアウトのモデル）から、各パネルの置き場（左 / 中央 / 右 / 下）、中央と下段のタブの並び（Scene、Game / Project、Console、Rendering Debugger）、幅と高さの比を取り出し、S-01 から作った期待値と比べる（C# の L1）。XML の全文の一致は使わない（AvalonDock の版で崩れるため）。幅と高さの比の許容は暫定値（案）±5%。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Layout/PanelIds.cs` | `SDEngine.Editor.Core.Layout.PanelIds` | 7 つのパネルの ContentId（`Hierarchy`、`Scene`、`Game`、`Inspector`、`Project`、`Console`、`RenderingDebugger`）。XAML、既定レイアウトの XML、テストで同じ名前を使う |
| Editor.Core | `Layout/LayoutSummary.cs` | `LayoutSummary`、`PanelPlacement`、`DockRegion` | 比べるための要約。パネルごとの置き場（`Left` / `Center` / `Right` / `Bottom`）、タブの並び、幅と高さの比だけを持つ |
| Editor.Core | `Layout/LayoutXmlReader.cs` | `LayoutXmlReader.Read(string xml)` | AvalonDock が保存した XML を `System.Xml.Linq` で読み、`LayoutSummary` を作る。AvalonDock と WPF に依存しない（`Editor.Core` は画面に依存しない） |
| Editor.Core | `Layout/LayoutComparer.cs` | `LayoutComparer.Compare(expected, actual, ratioTolerance)` | 置き場とタブの並びは完全一致、比は許容の範囲で比べ、食い違いを文章の一覧で返す（テストの失敗の理由に出す） |
| Editor | `Layout/DefaultLayout.xml` | — | 既定レイアウト（S-01）を AvalonDock の保存形式で書いたもの。保存したレイアウトが無いときに読む。L1 のテストもこのファイルを読む（XAML と二重に持たない） |
| Editor | `Layout/LayoutPersistence.cs` | `LayoutPersistence.Load(DockingManager)`、`Save(DockingManager)` | 起動時に、保存したレイアウトがあればそれを、無ければ `DefaultLayout.xml` を `XmlLayoutSerializer` で読む。`LayoutSerializationCallback` で ContentId からパネルの中身を結びつける。終了時（`MainWindow.Closing`）に保存する |
| Editor | `MainWindow.xaml`（変える） | `DockingManager` | 中身の無い `DockingManager` を置き、`LayoutPersistence` で配置を入れる。メニュー、ツールバー、ステータスバーは FR-EDT-05 |
| Editor | `Panels/PlaceholderPanel.xaml` | `PlaceholderPanel` | 中身がまだ無いパネル（Game は FR-GV-01、Rendering Debugger は FR-DBG-01 など）の入れ物。中身はその要件で替える |

- S-01 の配置: 左に Hierarchy、中央に Scene / Game のタブ、右に Inspector（ステータスバーの上まで縦いっぱい）、Hierarchy と Scene の下に Project / Console / Rendering Debugger のタブ。
- 色はテーマのキーだけを使う（FR-EDT-06 の受け入れ条件 (2)）。AvalonDock のテーマ（VS2013 Dark）は FR-EDT-06 で入れる。

### 手順

1. `PanelIds`、`LayoutSummary`、`LayoutXmlReader`、`LayoutComparer` を作る。テストを先に書く（下の 1、2）。
2. `DefaultLayout.xml` を、S-01 の配置で書く。`Editor.csproj` で出力にコピーし、テストからも同じファイルを読めるようにする（`Editor.Tests.csproj` に `<None Include=... Link=... CopyToOutputDirectory=...>` で足す）。
3. `PlaceholderPanel` と `LayoutPersistence` を作り、`MainWindow` で読む。保存先は「確認したいこと」の 3。
4. 往復のテスト（下の 3）を通す。動かす場所は「確認したいこと」の 2。
5. `Tests\RunTests.bat` を Debug と Release で通す。

### テストコード（`Tests/Editor.Tests/Layout/`）

```csharp
// Layout/DefaultLayoutTests.cs（受け入れ条件 2）
public sealed class DefaultLayoutTests
{
    [Fact]
    public void DefaultLayoutMatchesS01()
    {
        var xml = File.ReadAllText(TestPaths.DefaultLayoutXml);
        var actual = LayoutXmlReader.Read(xml);
        var differences = LayoutComparer.Compare(S01Layout.Expected, actual, ratioTolerance: 0.05);
        Assert.Empty(differences);
    }

    [Fact]
    public void CenterAndBottomTabsAreInS01Order()
    {
        var actual = LayoutXmlReader.Read(File.ReadAllText(TestPaths.DefaultLayoutXml));
        Assert.Equal([PanelIds.Scene, PanelIds.Game], actual.TabsIn(DockRegion.Center));
        Assert.Equal([PanelIds.Project, PanelIds.Console, PanelIds.RenderingDebugger], actual.TabsIn(DockRegion.Bottom));
    }
}

// Layout/LayoutXmlReaderTests.cs（読み取りそのものを、答えの分かっている小さな XML で確かめる）
[Fact]
public void ReaderFindsRegionsAndRatiosOfAKnownLayout()
{
    const string xml = /* 左 1*、右 3* の 2 枚だけのレイアウト */ "...";
    var summary = LayoutXmlReader.Read(xml);
    Assert.Equal(DockRegion.Left, summary.Panels["A"].Region);
    Assert.Equal(0.25, summary.Panels["A"].WidthRatio, precision: 6);
}

// 往復（受け入れ条件 1。動かす場所は「確認したいこと」の 2）
// 既定でない配置（Inspector を左に移したもの）を保存先に置いて起動 → 終了 → 保存された XML の要約が、置いたものと一致する
```

- `S01Layout.Expected` の比の値は「確認したいこと」の 1 が決まってから書く。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 保存と復元の往復 | 往復のテスト（置き場は「確認したいこと」の 2） | `Build/test-log.txt` の xUnit の結果 |
| 2. 既定レイアウトが S-01 と同じ | `DefaultLayoutTests`（C# の L1） | `Build/test-log.txt` の xUnit の結果 |
| （規約）C# の警告 0 | `TreatWarningsAsErrors` のもとで `RunTests.bat` の C# のビルドが通る | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。
- 起動した画面が S-01 の配置になっていることは、スクリーンショットを証拠に残す（L3 の代わりにはしない）。

### 実装で確かめること

- AvalonDock 5.0.2 の保存形式で、幅と高さが `DockWidth` / `DockHeight`（Star の値）として残り、`LayoutXmlReader` で比に直せるか。比に直せない形で保存されるときは、レイアウトのモデル（`LayoutRoot`）から読む方に替える（受け入れ条件は XML とモデルのどちらでもよい）。
- 自動で隠した（AutoHide）パネルとフロートのパネルが、保存と復元で同じ状態に戻るか。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **S-01 から作る期待値（幅と高さの比）の作り方。** 仕様書は「S-01 から作った期待値」とだけ書いている。おすすめ: S-01 の図の文字数で比を出す。横は左 19、中央 45、右 20 文字（左 0.23、中央 0.54、右 0.24）。縦は、Hierarchy と Scene の段が 11 行、下段が 3 行（上 0.79、下 0.21）。許容は ±5%。
2. **往復のテストを動かす場所。** AvalonDock の保存と読み込みは WPF の `DockingManager` が要り、`Editor.Tests`（`net10.0`、`Editor.Core` だけを参照）では動かない。おすすめ: `Tests/Editor.UiTests/`（L2）で、既定でない配置の XML を保存先に置いて Editor.exe を起動し、終了後に保存された XML の要約が置いたものと一致するかを見る。テストのプロジェクトを WPF に依存させない。
3. **レイアウトの保存先と、テストからの指定の仕方。** 個人の設定なので Git に入れない（[files-and-git](../../rules/files-and-git.md)）。おすすめ: `%LOCALAPPDATA%\SDEngine\Editor\Layout.xml`。テストのために Editor.exe に `--settings-dir <フォルダ>` を足す。
4. **保存したレイアウトが読めないとき（壊れている、知らないパネルがある）の扱い。** おすすめ: 既定レイアウトで起動し、Console に警告を出す（FR-EDT-12）。
