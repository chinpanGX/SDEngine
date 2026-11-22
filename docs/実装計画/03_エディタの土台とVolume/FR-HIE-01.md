# FR-HIE-01 Hierarchy のツリー表示と複数選択

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [24_Hierarchy](../../仕様書/エディタ/24_Hierarchy.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[24_Hierarchy](../../仕様書/エディタ/24_Hierarchy.md) §2、3.4 節、S-01）、Q-PLC-06（数百行）、Q-ECS-05（親と、並び順を持つ子のリスト）、D-TOON-05（ボーンもエンティティとして並ぶ）、U-12（ランタイムが止まっていても使える）、D-TST-09（共有のテスト用データは `Tests/Data/<機能>/`）、D-EDT-16（Editor.exe の `--test-scene`）、D-ENG-59（シーンのファイルは Unity と同じ YAML）、D-PH-20（名前の部分一致だけの最小の検索をここで作る）、D-ENG-52（エディタは `Hierarchy/` のフォルダ）、[40_検証](../../仕様書/品質/40_検証.md) §3.6、[実装で確定すること](../../仕様書/実装で確定すること.md)（規模と時間の暫定値）から作った。データは FR-ECS-06 の `SceneDocument`、シーン名と未保存マークは「シーンの保存と読み込み」（FR-EDT-09）の `SceneDocument`、選択は `SelectionService`（FR-INS-01 で作る最小の形。FR-EDT-10 が広げる。D-PH-17）、パネルの登録は FR-EDT-11 の属性（どれも表で前にある）。

### 受け入れ条件（仕様書のまま）

1. ViewModel テスト: Sponza と VRM のボーンを合わせた階層（数百行。Q-PLC-06）で、ツリーの構築が 500 ms 以下、選択・展開・検索がそれぞれ 100 ms 以下。
2. UI 自動化（FlaUI）: 同じ階層を表示したとき、画面の上に実際に作られた項目の数が 100 以下（仮想化の確認）。

10,000 ノードは基準にしない。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Hierarchy/HierarchyRowViewModel.cs` | `SDEngine.Editor.Core.Hierarchy.HierarchyRowViewModel` | 1 行。`Id`（`EntityId`）、`Name`、`Depth`、`HasChildren`、`IsExpanded`、`IsSelected` |
| Editor.Core | `Hierarchy/HierarchyViewModel.cs` | `HierarchyViewModel` | 見えている行だけを、上から順に平らに並べた `VisibleRows`（展開した親の子だけを入れる）。先頭はシーンの行（FR-ECS-06 の `SceneDocument` の `DisplayName` と、`IsDirty` のときの未保存マーク（*）。開いたファイルが無ければ `Untitled`）。`SceneDocument.Changed`（FR-ECS-06）の `EntityCreated`、`EntityDestroyed`、`EntityReparented`、`EntityInfo` の `name` の `FieldsChanged`、`DocumentReplaced` を受けて、変わった所だけを直す。`Click(id, modifiers)` で `SelectionService`（FR-INS-01 の最小の形。新しい並びを作って `Set` を呼ぶ。`Add` と `Toggle` は表で後ろの FR-EDT-10 が足す。D-PH-17）を変え、`SelectionService.Changed` で各行の `IsSelected` を直す。Ctrl は 1 つずつ足し外し、Shift は最後にクリックした行（基点）から、見えている行の範囲をまとめて選ぶ |
| Editor | `Hierarchy/HierarchyPanel.xaml(.cs)` | `HierarchyPanel` | `ListBox` に `VirtualizingStackPanel`（`IsVirtualizing`、`VirtualizationMode="Recycling"`）を使い、`Depth` で字下げする。上の行に作成メニューの場所（FR-HIE-03）と検索欄（下の最小の検索。FR-HIE-06 が広げる）。`[EditorPanel]` で登録する（FR-EDT-11）。AutomationId は `HierarchyList` |
| Editor.Core | `Hierarchy/HierarchySearchQuery.cs` | `HierarchySearchQuery`（最小の形） | 検索ボックスの文字を名前に含むか（大文字と小文字を区別しない）だけを見る（D-PH-20）。種類（`t:`）、空白で区切った語、検索を消したときの展開は、Hierarchy の検索（FR-HIE-06）が足す（D-PH-17） |
| Editor.Core | `Hierarchy/HierarchyViewModel.cs`（上と同じ） | `SearchText`（最小の形） | 空でないあいだは、当てはまるエンティティだけを、字下げなしの平らな一覧で `VisibleRows` に出す。空に戻したらツリーに戻す（D-PH-20） |
| テスト用データ | `Tests/Data/Hierarchy/LargeHierarchy.scene` | 大きな階層 | Sponza（Khronos 版）のノードの木と、`Assets/Characters/` の VRM のボーンの木から、名前と親子だけを抜き出した固定のファイル（FR-ECS-06 のシーンのファイルの形。D-ENG-59）。一度だけ作って Git に入れる（D-TST-09）。受け入れ条件 1、2 と FR-HIE-06 で使う |
| Editor | `App.xaml.cs`（変える） | `--test-scene <シーンのファイル>` | 起動時に FR-ECS-06 のシーンのファイル（YAML）を読む（D-EDT-16。UI テスト用）。基本コンポーネントの Inspector 表示（FR-INS-05）で足したものを使う |
| Tests | `Tests/Editor.Tests/Helpers/Measure.cs` | `Measure.Milliseconds(action)` | 1 回目（JIT の温め）を捨て、続く 5 回の最大値を返す |

- 平らな並びにするのは、WPF の `TreeView` より確実に仮想化が効くため（受け入れ条件 2）。
- 色はテーマのキーだけを使う（FR-EDT-06）。選択した行は `SelectionBackground`（FR-EDT-06 の `ThemeBrushTests` が `ListBoxItem` の選択の背景を確かめている）。

### 手順

1. テスト用の大きな階層 `Tests/Data/Hierarchy/LargeHierarchy.scene` を作る（Sponza は `Tools/GetSponza.ps1` で取ったものを読む。作った手順はコミットのメッセージに書く）。
2. `HierarchyRowViewModel`、`HierarchyViewModel` のテスト（下の 1〜4、6）を先に書き、作る。
3. 最小の検索（名前の部分一致だけ。D-PH-20）のテスト（下の 8）を先に書いて作り、時間のテスト（下の 5）を、検索を含めて通す。
4. `HierarchyPanel` を作り、FR-EDT-04 の Hierarchy の入れ物と替える。
5. UI 自動化（下の 7）。大きな階層は Editor.exe を `--test-scene` で起動して出す。
6. `Tests\RunTests.bat` を Debug と Release で通す。

### テストコード

```csharp
// Tests/Editor.Tests/Hierarchy/HierarchyViewModelTests.cs
[Fact]
public void RowsFollowTheChildOrderAndDepth()  // 1
{
    var (document, ids) = TestScenes.Tree("Root(A(A1,A2),B)");
    var hierarchy = new HierarchyViewModel(document, new SelectionService());
    hierarchy.ExpandAll();
    Assert.Equal(["Root", "A", "A1", "A2", "B"], hierarchy.VisibleRows.Skip(1).Select(row => row.Name));  // 先頭はシーンの行
    Assert.Equal([0, 1, 2, 2, 1], hierarchy.VisibleRows.Skip(1).Select(row => row.Depth));
}

[Fact]
public void CollapsingHidesTheDescendants() { /* A を閉じる → A1、A2 が VisibleRows から消える */ }  // 2

[Fact]
public void CtrlClickAddsToTheSelection()  // 3
{
    var (document, ids) = TestScenes.Tree("Root(A,B)");
    var selection = new SelectionService();
    var hierarchy = new HierarchyViewModel(document, selection);
    hierarchy.Click(ids["A"], ClickModifiers.None);
    hierarchy.Click(ids["B"], ClickModifiers.Ctrl);
    Assert.Equal([ids["A"], ids["B"]], selection.Selected);
}

[Fact]
public void NewEntityAppearsWithoutRebuildingAllRows() { /* 1 つ足す → 既存の行のオブジェクトはそのまま、行が 1 つ増える */ }  // 4

[Fact]
public void ShiftClickSelectsTheVisibleRangeFromTheAnchor()  // 6
{
    var (document, ids) = TestScenes.Tree("Root(A,B,C,D)");
    var selection = new SelectionService();
    var hierarchy = new HierarchyViewModel(document, selection);
    hierarchy.ExpandAll();
    hierarchy.Click(ids["B"], ClickModifiers.None);
    hierarchy.Click(ids["D"], ClickModifiers.Shift);
    Assert.Equal([ids["B"], ids["C"], ids["D"]], selection.Selected);
}

[Fact]
public void SceneRowShowsTheSceneNameAndTheUnsavedMark() { /* 名前の無いシーン → "Untitled"。編集 → "Untitled*"。保存（FR-EDT-09）→ * が消える */ }

// 5. 受け入れ条件 1（時間。Measure は 1 回目を捨て、続く 5 回の最大値）
[Fact]
public void LargeHierarchyIsBuiltSelectedAndExpandedInTime()
{
    var document = TestScenes.Load(TestPaths.LargeHierarchy);           // Tests/Data/Hierarchy/LargeHierarchy.scene
    var build = Measure.Milliseconds(() => new HierarchyViewModel(document, new SelectionService()));
    var hierarchy = new HierarchyViewModel(document, new SelectionService());
    var select = Measure.Milliseconds(() => hierarchy.Click(document.LastEntity, ClickModifiers.None));
    var expand = Measure.Milliseconds(() => { hierarchy.CollapseAll(); hierarchy.ExpandAll(); });
    var search = Measure.Milliseconds(() => { hierarchy.SearchText = "Spine"; hierarchy.SearchText = ""; });   // 最小の検索（D-PH-20）
    Assert.True(build <= 500, $"build {build} ms");
    Assert.True(select <= 100, $"select {select} ms");
    Assert.True(expand <= 100, $"expand {expand} ms");
    Assert.True(search <= 100, $"search {search} ms");
}

[Fact]
public void SearchShowsOnlyTheEntitiesWhoseNameContainsTheText()  // 8（最小の検索。D-PH-20）
{
    var (document, ids) = TestScenes.Tree("Root(Main Camera, Sun, Environment(Lamp))");
    var hierarchy = new HierarchyViewModel(document, new SelectionService()) { SearchText = "am" };
    Assert.Equal([ids["Main Camera"], ids["Lamp"]], hierarchy.VisibleRows.Skip(1).Select(row => row.Id));
    hierarchy.SearchText = "";
    Assert.Contains(hierarchy.VisibleRows, row => row.Id == ids["Environment"]);   // ツリーに戻る
}
```

```csharp
// 7. Tests/Editor.UiTests/Hierarchy/HierarchyUiTests.cs（受け入れ条件 2）
[Fact]
public void OnlyAFewRowsAreRealizedForALargeHierarchy()
{
    using var editor = EditorApp.Launch(testScene: TestPaths.LargeHierarchy);   // --test-scene
    var list = editor.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId("HierarchyList"));
    ExpandAllRows(list);   // キー操作（右矢印）で全部の行を開き、行の数を数百にする
    var realized = list.FindAllChildren(cf => cf.ByControlType(ControlType.ListItem)).Length;
    Assert.True(realized <= 100, $"realized {realized}");
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 構築 500 ms、選択・展開・検索 100 ms 以下 | `HierarchyViewModelTests`（時間を測った値もログに出す）。検索は名前の部分一致だけの最小の形で測る（D-PH-20） | `Build/test-log.txt`。測った値は [実装で確定すること](../../仕様書/実装で確定すること.md) の規模の行に記録する |
| 2. 作られた項目が 100 以下 | `HierarchyUiTests`（UI 自動化、L2） | `Build/test-results.txt` の UI 自動化の行 |
| （規約）C# の警告 0 | `RunTests.bat` の C# のビルド | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 実装で確かめること

- UIA から見える `ListItem` の数が、仮想化で実際に作られた行の数と一致するか（WPF の仮想化した一覧は、作られていない項目を UIA に出さないはず）。
- `LargeHierarchy.scene` の行数が「数百」に入るか（Sponza と VRM のボーンの数を数えて記録する）。

### 先に要るもの

- エディタ側のデータ保持（FR-ECS-06。`SceneDocument` と変更の通知）、Inspector のヘッダ（FR-INS-01。`SelectionService` の最小の形）
- パネル・エディタ拡張の属性とマクロ登録（FR-EDT-11。`[EditorPanel]`）、Unity 風ダークテーマ（FR-EDT-06）
- 基本コンポーネントの Inspector 表示（FR-INS-05。Editor.exe の `--test-scene`）
- 02 の要件と、シーンの保存と読み込み（FR-EDT-09）には頼らない。`LargeHierarchy.scene` は、Sponza の glTF と VRM の JSON の部分（`nodes`）を読む使い捨てのスクリプトで 1 度作って Git に入れるので、glTF のインポータ（02 の FR-PRJ-06）も要らない

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 大きな階層のテスト用データは、Sponza（Khronos 版）のノードの木と VRM のボーンの木から、名前と親子だけを抜き出した固定のファイルを一度作り、`Tests/Data/Hierarchy/LargeHierarchy.scene` に置く（中身は FR-ECS-06 のシーンのファイルの形。D-ENG-59）。置き場所は D-TST-09 に従う（おすすめの `Tests/Editor.Tests/Data/` から変えた）。
2. シーン名と未保存マークは、`SceneDocument`（FR-ECS-06 の `Data/SceneDocument.cs`。FR-EDT-09 が保存の操作を足す同じクラス）の `DisplayName` と `IsDirty` から出す。開いたファイルが無ければ `Untitled`。
3. UI 自動化で大きな階層を出すのは、Editor.exe の `--test-scene <シーンのファイル>`（D-EDT-16 に従う。おすすめの `--open-scene` の名前は使わない）。
4. 時間は、1 回目（JIT の温め）を捨て、続く 5 回の最大値で判定する。
5. Shift のクリックは、Unity と同じく、最後にクリックした行から見えている行の範囲をまとめて選ぶ。Ctrl は 1 つずつ足し外し。
6. 検索の 100 ms は、名前の部分一致だけの最小の検索をこの要件で作って確かめる。種類の絞り込みと検索を消したときの展開は、Hierarchy の検索（FR-HIE-06）が広げる（D-PH-20。以前の「検索の時間は FR-HIE-06 で確かめる」を置き換えた）。

### 決めたこと（2026-11-23。食い違いの直し。D-PH-15）

1. `SceneDocument` は FR-ECS-06 の `Data/SceneDocument.cs` の 1 つ。変更は `SceneDocument.Changed` で受ける（FR-ECS-06 で作る）。
2. 「先に要るもの」を足した（D-ENV-15）。FR-EDT-09 と 02 には頼らない。
