# FR-HIE-01 Hierarchy のツリー表示と複数選択

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [24_Hierarchy](../../仕様書/エディタ/24_Hierarchy.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[24_Hierarchy](../../仕様書/エディタ/24_Hierarchy.md) §2、3.4 節、S-01）、Q-PLC-06（数百行）、Q-ECS-05（親と、並び順を持つ子のリスト）、D-TOON-05（ボーンもエンティティとして並ぶ）、U-12（ランタイムが止まっていても使える）、[40_検証](../../仕様書/品質/40_検証.md) §3.6、[実装で確定すること](../../仕様書/実装で確定すること.md)（規模と時間の暫定値）から作った。データは FR-ECS-06 の `SceneDocument`、選択は FR-EDT-10 の `SelectionService`、パネルの登録は FR-EDT-11 の属性。

### 受け入れ条件（仕様書のまま）

1. ViewModel テスト: Sponza と VRM のボーンを合わせた階層（数百行。Q-PLC-06）で、ツリーの構築が 500 ms 以下、選択・展開・検索がそれぞれ 100 ms 以下。
2. UI 自動化（FlaUI）: 同じ階層を表示したとき、画面の上に実際に作られた項目の数が 100 以下（仮想化の確認）。

10,000 ノードは基準にしない。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Hierarchy/HierarchyRowViewModel.cs` | `SDEngine.Editor.Core.Hierarchy.HierarchyRowViewModel` | 1 行。`Id`（`EntityId`）、`Name`、`Depth`、`HasChildren`、`IsExpanded`、`IsSelected` |
| Editor.Core | `Hierarchy/HierarchyViewModel.cs` | `HierarchyViewModel` | 見えている行だけを、上から順に平らに並べた `VisibleRows`（展開した親の子だけを入れる）。先頭はシーンの行（シーン名と未保存マーク）。`SceneDocument` の変更（作成、削除、親子、名前）を受けて、変わった所だけを直す。`Click(id, modifiers)` で `SelectionService` を変え、`SelectionService.Changed` で各行の `IsSelected` を直す |
| Editor | `Panels/HierarchyPanel.xaml(.cs)` | `HierarchyPanel` | `ListBox` に `VirtualizingStackPanel`（`IsVirtualizing`、`VirtualizationMode="Recycling"`）を使い、`Depth` で字下げする。上の行に作成メニューの場所（FR-HIE-03。05）と検索欄（FR-HIE-06）。`[EditorPanel]` で登録する（FR-EDT-11）。AutomationId は `HierarchyList` |
| テスト | `Tests/Editor.Tests/Data/`（置き場所は「確認したいこと」の 1） | 大きな階層のテスト用データ | 数百行の木（名前と親子）。受け入れ条件 1、2 と FR-HIE-06 の検索の時間で使う |

- 平らな並びにするのは、WPF の `TreeView` より確実に仮想化が効くため（受け入れ条件 2）。
- 色はテーマのキーだけを使う（FR-EDT-06）。選択した行は `SelectionBackground`。

### 手順

1. テスト用の大きな階層を用意する（「確認したいこと」の 1）。
2. `HierarchyRowViewModel`、`HierarchyViewModel` のテスト（下の 1〜4）を先に書き、作る。
3. 時間のテスト（下の 5）を通す。測り方は「確認したいこと」の 4。検索の時間は FR-HIE-06 で足す。
4. `HierarchyPanel` を作り、FR-EDT-04 の Hierarchy の入れ物と替える。
5. UI 自動化（下の 6）。大きな階層を Editor.exe に出す方法は「確認したいこと」の 3。
6. FR-EDT-06 の UI 自動化に「選択した行の背景」を足す。FR-EDT-10 の 3 つの画面のテストに Hierarchy をつなぐ。
7. `Tests\RunTests.bat` を Debug と Release で通す。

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

// 5. 受け入れ条件 1（時間）
[Fact]
public void LargeHierarchyIsBuiltSelectedAndExpandedInTime()
{
    var document = TestScenes.Load(TestPaths.LargeHierarchy);           // 数百行
    var build = Measure.Milliseconds(() => new HierarchyViewModel(document, new SelectionService()));
    var hierarchy = new HierarchyViewModel(document, new SelectionService());
    var select = Measure.Milliseconds(() => hierarchy.Click(document.LastEntity, ClickModifiers.None));
    var expand = Measure.Milliseconds(() => hierarchy.ExpandAll());
    Assert.True(build <= 500, $"build {build} ms");
    Assert.True(select <= 100, $"select {select} ms");
    Assert.True(expand <= 100, $"expand {expand} ms");
}
```

```csharp
// 6. Tests/Editor.UiTests/HierarchyUiTests.cs（受け入れ条件 2）
[Fact]
public void OnlyAFewRowsAreRealizedForALargeHierarchy()
{
    using var editor = EditorApp.Launch(scene: TestPaths.LargeHierarchy);   // 出し方は「確認したいこと」の 3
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
| 1. 構築 500 ms、選択・展開 100 ms 以下 | `HierarchyViewModelTests`（時間を測った値もログに出す）。検索の 100 ms は FR-HIE-06 で確かめる | `Build/test-log.txt`。測った値は [実装で確定すること](../../仕様書/実装で確定すること.md) の規模の行に記録する |
| 2. 作られた項目が 100 以下 | `HierarchyUiTests`（UI 自動化、L2） | `Build/test-log.txt` |
| （規約）C# の警告 0 | `RunTests.bat` の C# のビルド | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 実装で確かめること

- UIA から見える `ListItem` の数が、仮想化で実際に作られた行の数と一致するか（WPF の仮想化した一覧は、作られていない項目を UIA に出さないはず）。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **大きな階層のテスト用データ。** Sponza は Git に入れず、セットアップのスクリプトで取る（[40_検証](../../仕様書/品質/40_検証.md) のシーンの表）ので、テストの時に無いことがある。おすすめ: Sponza（Khronos 版）のノードの木と、`Assets/Characters/` の VRM のボーンの木から、名前と親子だけを抜き出した固定のファイルを一度作り、`Tests/Editor.Tests/Data/LargeHierarchy.json` に置く（中身は FR-ECS-06 のシーン JSON の形）。
2. **シーン名と未保存マーク（*）の出どころ（順番の食い違い）。** シーンの保存と読み込み（FR-EDT-09）は 05 にある。おすすめ: 03 では、名前は `Untitled`（開いたファイルがあればその名前）、未保存マークは Undo の履歴が「保存した位置」から動いたら付ける。保存した位置を印す口は FR-EDT-08 の `UndoStack` に足し、保存の処理から呼ぶのは FR-EDT-09。
3. **UI 自動化で Editor.exe に大きな階層を出す方法。** シーンを開く操作（FR-EDT-09）は 05 にある。おすすめ: Editor.exe に `--open-scene <パス>` を足し、FR-ECS-06 のシーン JSON の読み込みを使う。
4. **時間の測り方。** 受け入れ条件は上限だけを書いている。おすすめ: 1 回目（JIT の温め）を捨て、続く 5 回の最大値で判定する。
5. **Shift のクリックの意味。** 仕様書は「Ctrl / Shift の複数選択」。おすすめ: Unity と同じく、Ctrl は 1 つずつ足し外し、Shift は最後にクリックした行から、見えている行の範囲をまとめて選ぶ。
