# FR-HIE-05 非アクティブの灰色表示

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [24_Hierarchy](../../仕様書/エディタ/24_Hierarchy.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[24_Hierarchy](../../仕様書/エディタ/24_Hierarchy.md) §2）、[20_ECS](../../仕様書/基盤/20_ECS.md) 3.3 節（手書きの窓口 `EntityInfo` の「有効」）、D-EDT-08 の色の表（補助・無効の文字 #A8A8A8）、D-ENG-52 から作った。有効の値は FR-ECS-06 の `EntityInfoView`、行は FR-HIE-01、色は FR-EDT-06 のテーマのキーを使う。有効・無効を切り替える操作は Inspector のヘッダ（FR-INS-01）。どれも表で前にある。

### 受け入れ条件（仕様書のまま）

1. ViewModel テスト。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Hierarchy/HierarchyRowViewModel.cs`（変える） | `IsActive` | その行のエンティティと祖先がすべて有効か（Unity と同じく、祖先のどれかが無効なら、自分が有効でも灰色）。`EntityInfo` の有効が変わったとき（Inspector からの変更、Undo / Redo、全体の読み直し）と、親が変わったとき（FR-HIE-02）に直す |
| Editor.Core | `Hierarchy/HierarchyViewModel.cs`（変える） | — | `SceneDocument.Changed`（FR-ECS-06）のうち、`EntityInfo` の `isActive` の `FieldsChanged`、`EntityReparented`、`DocumentReplaced` を受けて、その行と子孫の行の `IsActive` を直す |
| Editor | `Hierarchy/HierarchyPanel.xaml`（変える） | 行の文字の色 | `IsActive` が偽の行は、文字の色をテーマのキー `SubTextColor`（#A8A8A8。補助・無効の文字）にする。色を直書きしない（FR-EDT-06 の受け入れ条件 (2)） |

- 灰色は表示だけで、選択や編集はできる（Unity と同じ。仕様書は表示の色だけを決めている）。

### 手順

1. ViewModel のテスト（下の 1〜5）を先に書き、`IsActive` を作る。
2. 行のテンプレートで、`IsActive` を文字の色に結ぶ。
3. `Tests\RunTests.bat` を Debug と Release で通す。

### テストコード（`Tests/Editor.Tests/Hierarchy/InactiveRowTests.cs`）

```csharp
public sealed class InactiveRowTests
{
    [Fact]
    public void InactiveEntityRowIsMarkedInactive()  // 1
    {
        var (document, ids) = TestScenes.Tree("Root(A,B)");
        document.EntityInfo(ids["A"]).Active = false;
        var hierarchy = new HierarchyViewModel(document, new SelectionService());
        Assert.False(hierarchy.Row(ids["A"]).IsActive);
        Assert.True(hierarchy.Row(ids["B"]).IsActive);
    }

    [Fact]
    public void ChangingActiveUpdatesTheExistingRow()  // 2
    {
        var (document, ids) = TestScenes.Tree("Root(A)");
        var hierarchy = new HierarchyViewModel(document, new SelectionService());
        var row = hierarchy.Row(ids["A"]);
        var stack = new UndoStack();
        stack.Execute(SetFieldsCommand.Create(document, ids["A"], "EntityInfo", ("active", false)));
        Assert.False(row.IsActive);
        stack.Undo();                                 // Undo でも戻る
        Assert.True(row.IsActive);
    }

    [Fact]
    public void InactiveRowCanStillBeSelected()  // 3
    {
        var (document, ids) = TestScenes.Tree("Root(A)");
        document.EntityInfo(ids["A"]).Active = false;
        var selection = new SelectionService();
        new HierarchyViewModel(document, selection).Click(ids["A"], ClickModifiers.None);
        Assert.Equal([ids["A"]], selection.Selected);
    }

    [Fact]
    public void ChildOfAnInactiveParentIsShownInactive()  // 4
    {
        var (document, ids) = TestScenes.Tree("Root(A(A1(A2)))");
        var hierarchy = new HierarchyViewModel(document, new SelectionService());
        var stack = new UndoStack();
        stack.Execute(SetFieldsCommand.Create(document, ids["A"], "EntityInfo", ("active", false)));
        Assert.False(hierarchy.Row(ids["A1"]).IsActive);   // 自分は有効でも、祖先が無効なら灰色
        Assert.False(hierarchy.Row(ids["A2"]).IsActive);
        stack.Undo();
        Assert.True(hierarchy.Row(ids["A2"]).IsActive);
    }

    [Fact]
    public void MovingUnderAnInactiveParentMakesTheRowInactive() { /* A を無効の B の中へ動かす（FR-HIE-02）→ A は灰色。Undo で戻る */ }  // 5
}
```

- `EntityInfo` の有効のフィールド名（`active`）は、型情報の名前（FR-ECS-05、FR-ECS-06）に合わせる。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. ViewModel テスト | `InactiveRowTests` | `Build/test-log.txt` の xUnit の結果 |
| （規約）C# の警告 0 | `RunTests.bat` の C# のビルド | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。
- 無効の行と、その子の行が灰色で出ることは、スクリーンショットを証拠に残す（L3 の代わりにはしない）。

### 実装で確かめること

- 仮想化で使い回された行に、前の行の色が残らないこと（`IsActive` の結び付けで色が決まること）。
- 数百行（FR-HIE-01 の大きな階層）の根を無効にしたとき、子孫の行を直す時間が FR-HIE-01 の操作の時間（100 ms 以下）に収まるか。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 親が無効のときの子の表示は、Unity と同じく、祖先のどれかが無効なら自分が有効でも灰色にする（`IsActive` を「自分と祖先がすべて有効」にする）。

### 決めたこと（2026-11-23。食い違いの直し。D-PH-15）

1. 有効の変更と親子の変更は、FR-ECS-06 の `SceneDocument.Changed`（`FieldsChanged`、`EntityReparented`、`DocumentReplaced`）で受ける。
