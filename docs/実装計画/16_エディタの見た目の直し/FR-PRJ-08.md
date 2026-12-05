# FR-PRJ-08 Project のアイコンの大きさ

| 項目 | 内容 |
|---|---|
| まとまり | [16 エディタの見た目の直し](../16_エディタの見た目の直し.md) |
| 仕様書 | [26_Project](../../仕様書/エディタ/26_Project.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[26_Project](../../仕様書/エディタ/26_Project.md)）、D-EDT-47 (1)、D-EDT-48 (3)(5)(6)(7)、「Project のフォルダツリーとアセット一覧」（FR-PRJ-01）、Game View の選択を覚えておく形（`GameViewViewModel` と `EditorSettingsPaths.GameViewFile`）から作った。

### 先に要るもの

- 「Project のフォルダツリーとアセット一覧」（FR-PRJ-01）の D-EDT-44 の直し（ブランチ `impl/editor-look`）が `main` にマージされていること。同じ `ProjectPanel.xaml` のアセット一覧の項目を変えるため（単位 16-C）。
- 「ツリーの展開の矢印の背景」（FR-EDT-19）。同じ単位 16-C で先に作る（`ProjectPanel.xaml` と `ControlStyles.xaml` が重なる）。

### 受け入れ条件（仕様書のまま）

1. ViewModel テスト（C# の L1）: 大きさは 32〜96 px の範囲に収まり、範囲の外の値は端に寄せ、小数は 1 px に丸める。32 px では一覧の表示、33〜96 px ではアイコンの表示になる。既定は 64 px。
2. 保存と読み込みの往復テスト（C# の L1）: 大きさを変えて `Project.json` に保存し、新しい ViewModel で読み込むと同じ大きさになる。保存のファイルが無いときと壊れているときは 64 px で開く。
3. UI 自動化（FlaUI。本物の入力は使わない）: Project パネルのスライダーの値を RangeValue パターンで変えると、アセット一覧の項目のアイコンの大きさが変わり、左端にすると 1 行に 1 アセットの一覧になる。エディタを閉じて起動し直すと、スライダーの値が同じになる。

### 今の形（2026-12-05 に調べた）

- `Editor/Editor/Project/ProjectPanel.xaml` のアセット一覧は `ListBox x:Name="ItemList"`（AutomationId `Project_Items`）で、`ItemsPanel` は WrapPanel。項目は幅 72 の StackPanel に、アイコンの TextBlock（Material Symbols、`FontSize="40"`）、名前の TextBlock、リネームの TextBox を置く。スライダーは無い。
- 設定のファイルの置き場は `Editor/Editor.Core/Settings/EditorSettingsPaths.cs`（`Layout.xml`、`RuntimeLaunch.json`、`GameView.json`）。`GameViewViewModel` が、変えたときに JSON で書き、起動時に読む（無いときと壊れているときは既定）。
- サムネイルは作らない（D-SCOPE-11）。大きさを変えるのは種類ごとのアイコン（フォントの字）だけ。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Project/ProjectViewModel.cs`（変える） | `IconSize`（double。スライダーの値に結ぶ）、`IsListMode`（bool）、`MinIconSize` 32、`MaxIconSize` 96 | 1 px の整数に丸め、範囲に寄せて持つ。`IsListMode` は左端（32 px）のとき true で、33〜96 px はアイコンの表示（D-EDT-48 (3)）。変えたら保存する |
| Editor.Core | `Project/ProjectViewSettings.cs`（新規） | `Load(path)`、`Save(path, size)` | `GameViewViewModel` と同じく JSON で読み書きする。`DefaultIconSize` は 64 px。無いときと壊れているときも 64 px（D-EDT-48 (5)） |
| Editor.Core | `Settings/EditorSettingsPaths.cs`（変える） | `ProjectFile` | `Project.json`。`GameViewFile`（`GameView.json`）と同じ形で置く（D-EDT-48 (7)） |
| Editor | `Project/ProjectPanel.xaml`（変える） | スライダー（AutomationId `Project_IconSize`）、アイコンと一覧の 2 つの項目のテンプレート | アセット一覧の下に Slider（`Minimum` 32、`Maximum` 96、`SmallChange` 1、`TickFrequency` 1 と `IsSnapToTickEnabled` で 1 px ごと。D-EDT-48 (6)）。アイコンの表示では項目の幅とアイコンの字の大きさを `IconSize` に結ぶ。一覧の表示では `ItemsPanel` を縦の StackPanel（仮想化）にし、小さいアイコンと名前を 1 行に並べる |
| Editor | `MainWindow.xaml.cs`（変える） | `ProjectViewModel` を作るところ | 設定のファイルの場所を渡す |
| Editor.Tests | `Tests/Editor.Tests/Project/ProjectIconSizeTests.cs`（新規） | — | 受け入れ条件 1、2 |
| Editor.UiTests | `Tests/Editor.UiTests/Project/ProjectIconSizeUiTests.cs`（新規） | — | 受け入れ条件 3 |

- リネームの TextBox と、ドラッグ＆ドロップ（FR-PRJ-02）、選択、検索（FR-PRJ-07）は、どちらの表示でも同じに動く。既存の Project のテストを回して確かめる。
- 色は足さない。スライダーのスタイルがテーマに無ければ、`DarkTheme.xaml` の既存のキーだけで作る。

### 手順

1. テスト 1、2、3 を先に書き、失敗を確かめる。
2. `ProjectViewSettings` と `ProjectViewModel` の `IconSize`、`IsListMode` を作り、テスト 1、2 を通す。
3. `ProjectPanel.xaml` にスライダーと 2 つの表示を足し、テスト 3 を通す。
4. 既存の Project のテスト（`--filter "FullyQualifiedName~Project"`。Editor.Tests と Editor.UiTests）を回す。

### テストコード

```csharp
// Tests/Editor.Tests/Project/ProjectIconSizeTests.cs（受け入れ条件 1、2）
[Theory]
[InlineData(10, 32)]
[InlineData(33, 33)]
[InlineData(47.6, 48)]                          // 1 px に丸める
[InlineData(64, 64)]
[InlineData(200, 96)]
public void IconSizeIsClampedToRange(double input, double expected)
{
    var vm = ProjectTestFactory.Create();      // 既存の Project のテストの作り方に合わせる
    vm.IconSize = input;
    Assert.Equal(expected, vm.IconSize);
}

[Fact]
public void LeftEndSwitchesToListMode()
{
    var vm = ProjectTestFactory.Create();
    vm.IconSize = ProjectViewModel.MinIconSize;
    Assert.True(vm.IsListMode);
    vm.IconSize = 33;
    Assert.False(vm.IsListMode);                // 33〜96 px はアイコンの表示
}

[Fact]
public void IconSizeRoundTripsThroughSettingsFile()
{
    var file = TempFile();
    ProjectTestFactory.Create(settingsFile: file).IconSize = 80;
    Assert.Equal(80, ProjectTestFactory.Create(settingsFile: file).IconSize);
}

[Fact]
public void BrokenSettingsFileFallsBackToDefault()
{
    Assert.Equal(64, ProjectViewSettings.DefaultIconSize);
    Assert.Equal(64, ProjectTestFactory.Create(settingsFile: TempFile("{ broken")).IconSize);
    Assert.Equal(64, ProjectTestFactory.Create(settingsFile: MissingFile()).IconSize);
}

// Tests/Editor.UiTests/Project/ProjectIconSizeUiTests.cs（受け入れ条件 3。本物の入力は使わない）
[Fact]
public void SliderChangesIconSizeAndPersistsAcrossRestart()
{
    using var editor = EditorApp.Launch(settingsDir: tempDir);              // 既存の起動の手助け
    var slider = editor.FindById("Project_IconSize").Patterns.RangeValue.Pattern;
    slider.SetValue(96);
    var large = FirstItemIcon(editor).BoundingRectangle;
    slider.SetValue(48);
    Assert.True(FirstItemIcon(editor).BoundingRectangle.Height < large.Height);
    slider.SetValue(32);
    Assert.True(ItemsAreOnePerRow(editor));                                // 項目の Y がすべて違う
    editor.Close();
    using var again = EditorApp.Launch(settingsDir: tempDir);
    Assert.Equal(32, again.FindById("Project_IconSize").Patterns.RangeValue.Pattern.Value);
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 範囲と一覧の切り替え | `dotnet test Tests/Editor.Tests/Editor.Tests.csproj --filter "FullyQualifiedName~ProjectIconSize"` | テストの結果の行 |
| 2. 保存と読み込みの往復 | 同上 | 同上 |
| 3. スライダーと再起動 | `dotnet test Tests/Editor.UiTests/Editor.UiTests.csproj --filter "FullyQualifiedName~ProjectIconSize"` | テストの結果の行 |
| （規約）既存の Project のテスト | `--filter "FullyQualifiedName~Project"`（Editor.Tests と Editor.UiTests） | テストの結果の行 |
| （規約）C# の警告 0 | `pwsh -NoProfile -File Tools/sd.ps1 build -Project Editor` | 結果の 1 行 |

- 96 px、中ほど、左端（一覧）の 3 つのスクリーンショットを証拠に残す。利用者がまとまりのマージ後に見る。

### 実装で確かめること

- UI 自動化のテストで、設定の置き場をテスト用の一時フォルダにできるか（既存の UI 自動化が `Layout.xml` や `GameView.json` をどう分けているかに合わせる）。
- 一覧の表示に切り替えたとき、ListBox の選択とリネームの状態が保たれるか。

### 確認したいこと

- 無い（D-EDT-48 で決めた）。
