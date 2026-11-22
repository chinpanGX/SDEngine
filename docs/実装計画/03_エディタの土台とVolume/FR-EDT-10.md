# FR-EDT-10 Hierarchy・Scene View・Inspector の選択共有

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md) §2、「画面のつながり」）、U-04（エンティティは GUID で指す）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節（選択を書くのはエディタで、`SetSelection` でランタイムが写す。選択は digest に含めない）から作った。エンティティの ID（`EntityId`）とデータ（`SceneDocument`）は FR-ECS-06 のもの。

表の順（D-PH-14）で、この要件は Hierarchy（FR-HIE-01〜06）、Scene View のクリック選択（FR-SV-04）、Inspector（FR-INS-01）のあとにあり、3 つの画面を使う ViewModel テストをこの要件で書いて判定する。

選択の入れ物 `SelectionService` は、表で前にある「Inspector のヘッダ」（FR-INS-01）が最小の形（`Set(ids, primary)`、`Selected`、`Primary`、`Changed`）で作ってある（D-PH-17）。FR-SV-01、FR-SV-03、FR-SV-04、FR-HIE-01、FR-HIE-04 は、その最小の形の `Set` だけを使う。この要件では、それを広げる: `Add`、`Toggle`、`Clear`、主が外れたときの決まり、`SelectionPruner`、`SelectionSync`、`App.xaml.cs` で 1 つだけ作って 3 つの画面に渡すこと、3 つの画面のテストと判定。

### 受け入れ条件（仕様書のまま）

1. ViewModel テスト。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Selection/SelectionService.cs`（FR-INS-01 の最小の形を広げる） | `SDEngine.Editor.Core.Selection.SelectionService` | FR-INS-01 の `Set(ids, primary)`、`Selected`、`Primary`、`Changed` に、`Add(id)`、`Toggle(id)`、`Clear()` を足す。中身が変わったときだけ `Changed` を 1 回出す。主は最後に選んだもの（足したもの）で、主が外れたら残りの最後のものにする。FR-SV-04 の `ScenePickHandler` と FR-HIE-01 の `HierarchyViewModel` の足し外しを、`Add` と `Toggle` に置き換える |
| Editor.Core | `Selection/SelectionPruner.cs` | `SelectionPruner` | `SceneDocument` からエンティティが消えたら、選択からも外す（削除、Undo による作成の取り消し、全体の読み直し） |
| Editor.Core | `Selection/SelectionSync.cs` | `SelectionSync` | `Changed` のたびに `SetSelection{ids, primary}`（FR-EDT-03 のメッセージ）をランタイムへ送る（制御のコマンド。最新が勝つ）。つなぎ直したとき（FR-EDT-13、FR-EDT-15）は今の選択を送り直す。これより前の要件（FR-SV-03、FR-SV-05 など）のテストは、`SetSelection` をテストから直接送る |
| Editor | `App.xaml.cs`（変える） | — | `SelectionService` を 1 つだけ作り、Hierarchy、Scene View、Inspector の ViewModel に渡す |

- 選択はドキュメントではない（保存しない、digest に含めない。21 3.4 節）。選択の変更は Undo に積まない。
- ランタイムが止まっていても選択はできる（Hierarchy からの選択。U-12）。送信は、つないでいないあいだは送らない。

### 手順

1. FR-INS-01 の `SelectionService` に `Add`、`Toggle`、`Clear` と主の決まりを足す。テストを先に書く（下の 3、6。1 と 2 は FR-INS-01 で書いたもの）。`ScenePickHandler`（FR-SV-04）と `HierarchyViewModel`（FR-HIE-01）の足し外しを置き換え、それぞれのテストが通ることを確かめる。
2. `SelectionPruner` を作る（下の 4）。FR-HIE-04 の削除のあとに選択を空にする処理は残す。
3. `SelectionSync` を作る（下の 5）。送信の口は FR-EDT-03 のもの。
4. Hierarchy（FR-HIE-01）、Scene View（FR-SV-04 の `ScenePickHandler`）、Inspector（FR-INS-01）が同じ `SelectionService` を見ていることを、`App.xaml.cs` で確かめ、3 つの画面のテスト（下の 7）を書く。
5. `Tests\RunTests.bat` を Debug と Release で通す。

### テストコード（`Tests/Editor.Tests/Selection/`）

```csharp
public sealed class SelectionServiceTests
{
    // 1（FR-INS-01 で書く）
    [Fact]
    public void SetReplacesSelectionAndRaisesChangedOnce()
    {
        var selection = new SelectionService();
        var changes = 0;
        selection.Changed += (_, _) => ++changes;
        selection.Set([IdA, IdB], primary: IdB);
        Assert.Equal([IdA, IdB], selection.Selected);
        Assert.Equal(IdB, selection.Primary);
        Assert.Equal(1, changes);
    }

    // 2（FR-INS-01 で書く）
    [Fact]
    public void SettingTheSameSelectionRaisesNothing() { /* 同じ並びで 2 回 Set → Changed は 1 回 */ }

    // 3
    [Fact]
    public void AddKeepsThePreviousSelectionAndMakesTheNewOnePrimary() { /* Set([A]) → Add(B) → [A, B]、主は B */ }

    // 4
    [Fact]
    public void DeletedEntityLeavesTheSelection()
    {
        var (document, ids) = TestScenes.ThreeEntities();
        var selection = new SelectionService();
        using var pruner = new SelectionPruner(document, selection);
        selection.Set(ids, primary: ids[2]);
        document.Destroy(ids[2]);
        Assert.Equal(ids[..2], selection.Selected);
        Assert.Equal(ids[1], selection.Primary);                  // 主が外れたら残りの最後
    }

    // 5
    [Fact]
    public void ChangeIsSentAsSetSelection()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var selection = new SelectionService();
        using var sync = new SelectionSync(selection, channel);
        selection.Set([IdA], primary: IdA);
        Assert.Equal([IdA], channel.LastSent<SetSelection>().Ids);
    }

    // 6
    [Fact]
    public void ToggleOfThePrimaryMovesPrimaryToTheLastRemaining() { /* Set([A, B, C], C) → Toggle(C) → 主は B */ }
}

// 7. 3 つの画面が同じ選択を見る
[Fact]
public void HierarchySceneViewAndInspectorSeeTheSameSelection()
{
    var (document, ids) = TestScenes.ThreeEntities();
    var selection = new SelectionService();
    var hierarchy = new HierarchyViewModel(document, selection);
    var picks = new ScenePickHandler(selection, connected: () => true);
    var inspector = new InspectorViewModel(document, selection, new UndoStack(), TestSchemas.Basic);   // FR-INS-01 のコンストラクタの形

    hierarchy.Click(ids[1], ClickModifiers.None);                             // Hierarchy で選ぶ
    Assert.Equal(ids[1], inspector.TargetId);
    picks.OnPicked(new Picked { Guid = ids[2], Ctrl = false, Shift = false });  // Scene View で選ぶ（FR-SV-04）
    Assert.True(hierarchy.Row(ids[2]).IsSelected);
    Assert.False(hierarchy.Row(ids[1]).IsSelected);
    Assert.Equal(ids[2], inspector.TargetId);
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. ViewModel テスト | `SelectionServiceTests` と、3 つの画面を使うテスト（7） | `Build/test-log.txt` の xUnit の結果 |
| （規約）C# の警告 0 | `RunTests.bat` の C# のビルド | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 実装で確かめること

- `Changed` の受け手（Hierarchy の行の更新）が、数百行（Q-PLC-06）でも FR-HIE-01 の時間（選択 100 ms 以下）に収まるか。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 選択の変更は Undo に積まない（選択はドキュメントではない。21 3.4 節）。
2. 主の選択（`Primary`）は、最後に選んだもの（足したもの）にする。主が外れたら、残りの最後のものにする。
3. `SelectionService` は FR-INS-01 で最小の形（`Set`、`Selected`、`Primary`、`Changed`）を作り、この要件で広げる（D-PH-17）。FR-EDT-10 より前の要件は最小の形の `Set` だけを使い、ランタイムへの選択の送信（`SelectionSync`）はこの要件で作る。
4. `InspectorViewModel` のコンストラクタ（2026-11-23）: FR-INS-01 の `(SceneDocument scene, SelectionService selection, UndoStack undo, SchemaDocument schema)` にそろえた。`TargetId` も FR-INS-01 で作る。
