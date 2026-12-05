# FR-EDT-19 ツリーの展開の矢印の背景

| 項目 | 内容 |
|---|---|
| まとまり | [16 エディタの見た目の直し](../16_エディタの見た目の直し.md) |
| 仕様書 | [22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md)）、D-EDT-47 (4)、D-EDT-44（Hierarchy と Project のツリーの見た目）、D-EDT-08（色の表とコントラスト 4.5:1）、D-EDT-17（画素ではなく WPF のブラシの解決で確かめる）から作った。

### 先に要るもの

- 「Hierarchy のツリーの見た目」（FR-HIE-01）と「Project のフォルダツリーとアセット一覧」（FR-PRJ-01）の D-EDT-44 の直し（ブランチ `impl/editor-look`）が `main` にマージされていること。同じ `ControlStyles.xaml` の `TreeExpanderToggle` を変えるため（単位 16-C）。

### 受け入れ条件（仕様書のまま）

1. テストのプロセスの中で WPF の部品を調べるテスト（L1。D-EDT-17 と同じく画素は見ない）: 実際の Hierarchy パネルと Project パネル（フォルダツリー）を読み込み、子のある行の展開の矢印の部品について、通常、ホバー、展開した状態のそれぞれで、背景が透明か、そのビューの背景と同じテーマのキーのブラシに解決される（白や既定のテーマの色に解決されない）。
2. (1) の各状態で、矢印の文字とビューの背景のコントラストが 4.5:1 以上。

### 今の原因（2026-12-05 に調べた）

- `main` の `Editor/Editor/Themes/ControlStyles.xaml` の `TreeExpanderToggle`（ToggleButton のスタイル）は、テンプレートの Border が `Background="{TemplateBinding Background}"` を持つが、スタイルに `Background` の Setter が無い。ToggleButton の既定のスタイル（Aero2、明るい地）の背景が残り、白い四角に見えると考えられる。
- `impl/editor-look`（未マージ）は、`TreeExpanderToggle` に `Background` を `Transparent` にする Setter をすでに足している。マージ後に白い四角が残るかどうかと、残るなら原因（ホバーや押下のトリガ、Hierarchy の `ToggleButton x:Name="Expander"` のローカルの値など）を、実装の最初に確かめる。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor | `Themes/ControlStyles.xaml`（変える） | `TreeExpanderToggle` | 背景を `Transparent` にする Setter を置き、通常、ホバー、押下、展開（`IsChecked`）のトリガでも背景を明るい色にしない。矢印の文字は `TextColorBrush`。新しい色は足さない |
| Editor | `Hierarchy/HierarchyPanel.xaml`、`Project/ProjectPanel.xaml`（変えることがある） | 展開の矢印 | ローカルの `Background` や既定のスタイルが当たっていれば、`TreeExpanderToggle` に任せる |
| Editor.Windows.Tests | `Tests/Editor.Windows.Tests/Theme/TreeExpanderBackgroundTests.cs`（新規） | — | 受け入れ条件 1、2 |

- 色は `DarkTheme.xaml` の既存のキーだけを `DynamicResource` で使う。D-EDT-08 の表にない色が要るときは、実装せずに報告する。

### 手順

1. `impl/editor-look` のマージ後の `main` で、白い四角が出るかと、その原因を確かめて報告に書く。
2. テストを先に書き、失敗を確かめる（白い四角が出ないときは、テストが今の正しい状態で通ることを確かめ、直しは要らないと報告する）。
3. `TreeExpanderToggle` を直し、テストを通す。
4. 既存の `--filter "FullyQualifiedName~Theme"` を両方のテストのプロジェクトで回す。

### テストコード

```csharp
// Tests/Editor.Windows.Tests/Theme/TreeExpanderBackgroundTests.cs（受け入れ条件 1、2。画素は見ない）
[Theory]
[InlineData("Hierarchy")]
[InlineData("Project")]
public void ExpanderBackgroundMatchesViewBackground(string panel) => StaTest.Run(() =>
{
    var resources = ThemeBrushTests.EnsureApplication();          // 既存の手助け
    var view = panel == "Hierarchy" ? HostHierarchyWithChild() : HostProjectTreeWithChild();
    var expander = FindExpanderOfFirstParentRow(view);            // ToggleButton（TreeExpanderToggle）
    var viewBackground = EffectiveBackground(view);               // ビューのテーマのブラシ

    AssertTransparentOrSame(BackgroundOf(expander), viewBackground);          // 通常
    expander.IsChecked = true;
    AssertTransparentOrSame(BackgroundOf(expander), viewBackground);          // 展開
    AssertTriggerSettersTransparentOrSame(expander, "IsMouseOver", viewBackground); // ホバー（トリガの Setter を読む）
    Assert.True(Contrast.Ratio(ForegroundOf(expander), viewBackground) >= 4.5);
});
```

- ホバーは本物のマウスで作らず、テンプレートのトリガの Setter の値を読む（FR-EDT-17 と同じ）。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 矢印の背景がビューと同じ | `dotnet test Tests/Editor.Windows.Tests/Editor.Windows.Tests.csproj --filter "FullyQualifiedName~TreeExpanderBackground"` | テストの結果の行 |
| 2. コントラスト 4.5:1 以上 | 同上 | 同上 |
| （規約）既存のテーマのテスト | `--filter "FullyQualifiedName~Theme"`（両方のプロジェクト） | テストの結果の行 |
| （規約）C# の警告 0 | `pwsh -NoProfile -File Tools/sd.ps1 build -Project Editor` | 結果の 1 行 |

- Hierarchy と Project のツリーのスクリーンショットを証拠に残す。利用者がまとまりのマージ後に見る。

### 実装で確かめること

- `HierarchyPanel` と `ProjectPanel` を、ViewModel のスタブでテストの中に置き、子のある行を出せるか（FR-EDT-17 の `ThemeInputPartsTests` の置き方を使う）。
- Hierarchy の矢印（`impl/editor-look` では ListBox の行の中の ToggleButton）と Project の矢印（TreeViewItem のテンプレートの中）を、同じ手助けで探せるか。

### 確認したいこと

- 「ビューの背景と同じ」を、背景を `Transparent` にして行の背景を透かす形で満たしてよいか。選択した行やホバーした行では、矢印の後ろは行の色（`SelectionBackgroundBrush`、`HoverBackgroundBrush`）になる。おすすめ: 透明にする（行と矢印の背景が切れない。Unity と同じ）。
