# FR-EDT-17 ダークテーマの入力部品と選択行

| 項目 | 内容 |
|---|---|
| まとまり | [16 エディタの見た目の直し](../16_エディタの見た目の直し.md) |
| 仕様書 | [22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md)）、D-EDT-42、D-EDT-08（色の表とコントラスト 4.5:1）、D-EDT-17（画素ではなく WPF のブラシの解決で確かめる）、ダークテーマ（FR-EDT-06。[作業の計画](../03_エディタの土台とVolume/FR-EDT-06.md)）から作った。

### 受け入れ条件（仕様書のまま）

1. 実際のパネル（Project パネル、Scene View のツールバー、AssetPicker）を読み込み、ComboBox の閉じた状態とポップアップと項目（通常、ホバー、選択）、フォーカスが外れた選択行、フォーカス中の TextBox の背景と文字が、テーマのキーのブラシに解決される。画素ではなく、テストのプロセスの中で WPF の部品のブラシを調べる（D-EDT-17 と同じ）。
2. (1) の各組で、文字と背景のコントラストが 4.5:1 以上。
3. テーマのファイル以外の XAML で、`ItemContainerStyle` などのローカルのスタイルが、テーマのスタイルがある型に対して `BasedOn` を持つ（ファイルを検索するテスト）。

### 今の原因（2026-12-03 に調べた）

- `Editor/Editor/Themes/ControlStyles.xaml` に ComboBox と ComboBoxItem のスタイルが無い。Aero2 の既定のテンプレート（明るい地）に、テーマの明るい文字（`TextColorBrush`）が載る。
- ローカルのスタイルに `BasedOn` が無く、テーマのスタイルが外れている:
  - `Editor/Editor/Project/ProjectPanel.xaml:28-33`（TreeViewItem）。
  - `Editor/Editor/Inspector/AssetPickerWindow.xaml:21-26`（ListBoxItem）。
  - `Editor/Editor/Debugger/RenderGraphViewer.xaml:13`（`PassHeaderItem`。ListBoxItem）。
- `Editor/Editor/SceneView/SceneViewToolbar.xaml` の ComboBox 2 つ（DrawMode と DebugView、60 行目と 65 行目）が、ローカルの `Foreground` と `Background` を持つ。ローカルの値はスタイルより強いので、テーマの ComboBox のスタイルを足しても背景が `PanelBackgroundBrush` のまま残る。ほかの XAML の ComboBox はローカルの色を持たない（2026-12-03 に調べた）。
- フォーカスが外れた選択行が Aero2 の明るい灰色になる（上の `BasedOn` の欠けによる。テーマの ListBoxItem と TreeViewItem のテンプレートは選択の色を持っている）。
- 既存の `ThemeBrushTests` は、テストの中で作った窓の部品だけを見るので、実パネルのローカルのスタイルの欠けに気づけなかった。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor | `Themes/ControlStyles.xaml`（変える） | 暗黙のスタイル `ComboBox`、`ComboBoxItem`、ComboBox 用の `ToggleButton`（キー付き） | ComboBox のテンプレート（閉じた状態は `InputBackgroundBrush` と `BorderColorBrush`、ポップアップは `PanelBackgroundBrush`、項目のホバーは `HoverBackgroundBrush`、選択は `SelectionBackgroundBrush`、文字は `TextColorBrush`、無効は `SubTextColorBrush`）。色は `DarkTheme.xaml` の既存のキーだけを `DynamicResource` で使う |
| Editor | `Themes/ControlStyles.xaml`（変えることがある） | `ListBoxItem`、`TreeViewItem` のトリガ | 今のテンプレートは `IsSelected` のトリガだけで、フォーカスに依らず `SelectionBackgroundBrush` になるはず。`BasedOn` を足したあともフォーカスが外れた選択行が明るいときだけ、`Selector.IsSelectionActive` が False のトリガを足す（色は `SelectionBackgroundBrush` か `HoverBackgroundBrush`。報告に書く） |
| Editor | `SceneView/SceneViewToolbar.xaml`（変える） | DrawMode と DebugView の ComboBox | ローカルの `Foreground` と `Background` を消し、テーマのスタイルに任せる |
| Editor | `Project/ProjectPanel.xaml`、`Inspector/AssetPickerWindow.xaml`、`Debugger/RenderGraphViewer.xaml`（変える） | ローカルのスタイル | `BasedOn="{StaticResource {x:Type TreeViewItem}}"` などを足す。ほかに `BasedOn` の無いローカルのスタイルがあれば、同じく足す（下のテスト 3 が見つける） |
| Editor.Windows.Tests | `Tests/Editor.Windows.Tests/Theme/ThemeInputPartsTests.cs`（新規） | — | 受け入れ条件 1、2。実パネルを読み込み、ブラシとコントラストを調べる |
| Editor.Tests | `Tests/Editor.Tests/Theme/LocalStyleBasedOnTests.cs`（新規） | — | 受け入れ条件 3。ファイルを検索する。テーマの暗黙のスタイルの型を集める手助けも、このファイルに置く（`ThemeFile.EditorSourceRoot` を使う） |

- 新しい色は足さない。D-EDT-08 の表にない色が要るときは、実装せずに報告する。
- `MainWindow.xaml:14` の `MenuEntryStyle`（MenuItem、`BasedOn` 無し）もテスト 3 の対象になる。見た目が変わるので、直したら MenuItem の既存のテストを回す。
- 編集できる ComboBox（`IsEditable="True"`）は今は無い。テンプレートは編集できない形だけでよい。

### 手順

1. テスト 3（`LocalStyleBasedOnTests`）とテスト 1、2（`ThemeInputPartsTests`）を先に書き、失敗を確かめる。
2. `ProjectPanel.xaml`、`AssetPickerWindow.xaml`、`RenderGraphViewer.xaml` ほか、テスト 3 が出したファイルに `BasedOn` を足し、テスト 3 を通す。
3. `ControlStyles.xaml` に ComboBox と ComboBoxItem のスタイルを足す。フォーカスが外れた選択行がまだ明るければ、ListBoxItem と TreeViewItem にトリガを足す。テスト 1、2 を通す。
4. `SceneViewToolbar.xaml` の ComboBox のローカルの色を消す。
5. 既存の `ThemeBrushTests`、`ThemeColorTests`、`NoHardcodedColorTests` を回す。

### テストコード

```csharp
// Tests/Editor.Tests/Theme/LocalStyleBasedOnTests.cs（受け入れ条件 3。XAML を XML として読む。WPF は使わない）
[Fact]
public void LocalStylesForThemedTypesHaveBasedOn()
{
    // 新しい手助け: ControlStyles.xaml の x:Key の無い Style の TargetType を集める（"ComboBox"、"ListBoxItem"、"TreeViewItem" など）
    var themed = ImplicitStyleTypes(Path.Combine(ThemeFile.EditorSourceRoot, "Themes", "ControlStyles.xaml"));
    var offenders = Directory.EnumerateFiles(ThemeFile.EditorSourceRoot, "*.xaml", SearchOption.AllDirectories)
        .Where(path => !path.Contains($"{Path.DirectorySeparatorChar}Themes{Path.DirectorySeparatorChar}"))
        .SelectMany(path => LocalStyleFinder.WithoutBasedOn(path, themed))   // ファイルと行
        .ToList();
    Assert.Empty(offenders);
}

// Tests/Editor.Windows.Tests/Theme/ThemeInputPartsTests.cs（受け入れ条件 1、2。テストのプロセスの中の WPF。画素は見ない）
[Fact]
public void ComboBoxOfSceneViewToolbarResolvesToThemeBrushes() => StaTest.Run(() =>
{
    var resources = ThemeBrushTests.EnsureApplication();   // 既存の手助け。App.Resources にテーマを読む
    var toolbar = Host(new SceneViewToolbar());           // 窓に置き、レイアウトを済ませる
    var combo = FindFirst<ComboBox>(toolbar);
    AssertPart(BackgroundOf(combo), ForegroundOf(combo), resources, "InputBackgroundBrush");
    combo.IsDropDownOpen = true;
    var popupBorder = PopupRootBorder(combo);
    AssertPart(popupBorder.Background, combo.Foreground, resources, "PanelBackgroundBrush");
    var item = (ComboBoxItem)combo.ItemContainerGenerator.ContainerFromIndex(0);
    combo.SelectedIndex = 0;
    AssertPart(BackgroundOf(item), item.Foreground, resources, "SelectionBackgroundBrush");
});

[Fact]
public void SelectedRowOfProjectPanelKeepsThemeBrushWithoutFocus() => StaTest.Run(() =>
{
    // ProjectPanel を読み、TreeViewItem を選び、フォーカスをほかの TextBox に移してから背景を調べる
});

[Fact]
public void SelectedRowOfAssetPickerKeepsThemeBrushWithoutFocus() => StaTest.Run(() => { /* ListBoxItem で同じ */ });

[Fact]
public void FocusedTextBoxResolvesToThemeBrushes() => StaTest.Run(() => { /* Keyboard.Focus のあと、背景と文字 */ });

[Fact]
public void DisabledComboBoxResolvesToThemeBrushes() => StaTest.Run(() => { /* LightingPanel の IsEnabled="False" の ComboBox。文字は SubTextColorBrush */ });

// AssertPart: 背景がテーマのキーのブラシの色と一致し、文字の色と背景の色のコントラスト（Tests/Editor.Tests/Theme/Contrast.cs と同じ式）が 4.5 以上
```

- ホバーは `IsMouseOver` を本物のマウスで作れない（UI 自動化と同じく、本物の入力を使わない）。テンプレートのトリガの `Setter` の値を読んで、テーマのキーのブラシかを確かめる。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 実パネルの部品がテーマのブラシ | `dotnet test Tests/Editor.Windows.Tests/Editor.Windows.Tests.csproj --filter "FullyQualifiedName~ThemeInputParts"` | テストの結果の行 |
| 2. コントラスト 4.5:1 以上 | 同上（`AssertPart` の中） | 同上 |
| 3. ローカルのスタイルの `BasedOn` | `dotnet test Tests/Editor.Tests/Editor.Tests.csproj --filter "FullyQualifiedName~LocalStyleBasedOn"` | テストの結果の行 |
| （規約）既存のテーマのテスト | `--filter "FullyQualifiedName~Theme"`（両方のプロジェクト） | テストの結果の行 |
| （規約）C# の警告 0 | `pwsh -NoProfile -File Tools/sd.ps1 build -Project Editor` | 結果の 1 行 |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。
- 見た目（Scene のツールバーの ComboBox を開いたとき、Project の選択行）のスクリーンショットを証拠に残す。人の目視は [人の確認](../99_人の確認.md) に回さず、利用者がまとまりのマージ後に見る。

### 実装で確かめること

- `StaTest.Run` の中で ComboBox のポップアップを開き、`Popup.Child` の Border を取れるか（取れなければ `Dispatcher` を回してから取る）。
- `SceneViewToolbar` と `ProjectPanel` を、ViewModel なしでテストの中に置けるか。置けなければ、既存のテストのスタブの ViewModel を使う。
- `Selector.IsSelectionActive` のトリガが、今の ListBoxItem と TreeViewItem のテンプレートのどこにあるか。

### 確認したいこと

- 無い（D-EDT-42 で決めた範囲で作る）。
