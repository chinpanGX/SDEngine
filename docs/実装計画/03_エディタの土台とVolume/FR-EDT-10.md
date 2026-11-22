# FR-EDT-10 Hierarchy・Scene View・Inspector の選択共有

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[22_エディタ共通](../../仕様書/エディタ/22_エディタ共通.md) §2、「画面のつながり」）、U-04（エンティティは GUID で指す）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) 3.4 節（選択を書くのはエディタで、`SetSelection` でランタイムが写す。選択は digest に含めない）から作った。エンティティの ID（`EntityId`）とデータ（`SceneDocument`）は FR-ECS-06 のもの。

Hierarchy（FR-HIE-01）、Scene View のクリック選択（FR-SV-04）、Inspector（FR-INS-01）は、この表より後で作る。この要件では選択の入れ物と送信を作り、3 つがそろった時点で、3 つを使う ViewModel テストを足して判定する。

### 受け入れ条件（仕様書のまま）

1. ViewModel テスト。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Selection/SelectionService.cs` | `SDEngine.Editor.Core.Selection.SelectionService` | 選ばれている `EntityId` の並びと、主の選択（`Primary`）。`Set(ids, primary)`、`Add(id)`、`Toggle(id)`、`Clear()`。中身が変わったときだけ `Changed` を 1 回出す |
| Editor.Core | `Selection/SelectionPruner.cs` | `SelectionPruner` | `SceneDocument` からエンティティが消えたら、選択からも外す（削除、Undo による削除の取り消し、全体の読み直し） |
| Editor.Core | `Selection/SelectionSync.cs` | `SelectionSync` | `Changed` のたびに `SetSelection{ids, primary}` をランタイムへ送る（制御のコマンド。最新が勝つ）。つなぎ直したとき（FR-EDT-13、FR-EDT-15）は今の選択を送り直す |
| Editor | `App.xaml.cs`（変える） | — | `SelectionService` を 1 つだけ作り、Hierarchy、Scene View、Inspector の ViewModel に渡す |

- 選択はドキュメントではない（保存しない、digest に含めない。21 3.4 節）。
- ランタイムが止まっていても選択はできる（Hierarchy からの選択。U-12）。送信は、つないでいないあいだは送らない。

### 手順

1. `SelectionService` を作る。テストを先に書く（下の 1〜3）。
2. `SelectionPruner` を作る（下の 4）。
3. `SelectionSync` を作る（下の 5）。送信の口は FR-EDT-03 のもの。
4. FR-HIE-01、FR-SV-04、FR-INS-01 を作るときに、それぞれの ViewModel が `SelectionService` を見るようにし、3 つがそろったら下の 6 を足す。
5. `Tests\RunTests.bat` を Debug と Release で通す。

### テストコード（`Tests/Editor.Tests/Selection/`）

```csharp
public sealed class SelectionServiceTests
{
    // 1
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

    // 2
    [Fact]
    public void SettingTheSameSelectionRaisesNothing() { /* 同じ並びで 2 回 Set → Changed は 1 回 */ }

    // 3
    [Fact]
    public void AddKeepsThePreviousSelection() { /* Set([A]) → Add(B) → [A, B]、主は B */ }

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
}

// 6. 3 つの画面が同じ選択を見る（FR-HIE-01、FR-SV-04、FR-INS-01 のあとに足す）
[Fact]
public void HierarchySceneViewAndInspectorSeeTheSameSelection()
{
    var (document, ids) = TestScenes.ThreeEntities();
    var selection = new SelectionService();
    var hierarchy = new HierarchyViewModel(document, selection);
    var sceneView = new SceneViewViewModel(selection, new FakeRuntimeChannel());
    var inspector = new InspectorViewModel(document, selection, TestSchemas.Basic);

    hierarchy.Click(ids[1], ClickModifiers.None);               // Hierarchy で選ぶ
    Assert.Equal(ids[1], inspector.TargetId);
    sceneView.OnPicked(ids[2], ClickModifiers.None);             // Scene View で選ぶ
    Assert.True(hierarchy.Row(ids[2]).IsSelected);
    Assert.False(hierarchy.Row(ids[1]).IsSelected);
    Assert.Equal(ids[2], inspector.TargetId);
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. ViewModel テスト | `SelectionServiceTests` と、3 つの画面を使うテスト（FR-INS-01 のあとで判定。それまでは「実装済み・未検証」） | `Build/test-log.txt` の xUnit の結果 |
| （規約）C# の警告 0 | `RunTests.bat` の C# のビルド | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 実装で確かめること

- `Changed` の受け手（Hierarchy の行の更新）が、数百行（Q-PLC-06）でも FR-HIE-01 の時間（選択 100 ms 以下）に収まるか。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **選択の変更を Undo に積むか。** 仕様書は「すべての編集操作」を Undo の対象にしている。選択はドキュメントではない（21 3.4 節）。おすすめ: 積まない。
2. **主の選択（`Primary`）の決め方。** 複数選択での同時編集は作らない（D-SCOPE-11）ので、Inspector が出すのは 1 つ。おすすめ: 最後に選んだもの（追加したもの）を主にする。主が外れたら、残りの最後のものにする。
