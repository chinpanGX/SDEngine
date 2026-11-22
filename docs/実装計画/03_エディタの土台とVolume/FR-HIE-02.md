# FR-HIE-02 Hierarchy のドラッグ＆ドロップ

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [24_Hierarchy](../../仕様書/エディタ/24_Hierarchy.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[24_Hierarchy](../../仕様書/エディタ/24_Hierarchy.md) §2、3.4 節の「UI 自動化に載せる操作」）、Q-ECS-05（親と、並び順を持つ子のリスト）、D-EDT-10、Q-EDT-12（複数選択の操作は 1 回の Undo）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) の「編集の流れ」とメッセージの一覧（`Reparent{guid, parent, index}`、`SetFields`、`Batch` は 1 つの `seq`）、D-ENG-52 から作った。Undo は FR-EDT-08、行の並びは FR-HIE-01、送信は FR-EDT-03 の `EditCommandBuilder`、Transform の手書きの窓口 `TransformView` は FR-ECS-06（どれも表で前にある）。

Project から Hierarchy へのドロップ（FR-PRJ-02）は、このまとまりの後のほうで作る。この要件は Hierarchy の中の移動だけ。UI 自動化には載せず、コマンドの C# テストで確かめる（3.4 節）。

### 受け入れ条件（仕様書のまま）

1. Undo できる（コマンドの C# テスト）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Undo/ReparentCommand.cs` | `SDEngine.Editor.Core.Undo.ReparentCommand` | 1 つのエンティティの親と兄弟の中の位置を変える。Unity と同じく、ワールドの位置・回転・拡大を保ち、新しい親から見たローカルの Transform を計算し直して `TransformView` に入れる。前の親、位置、ローカルの Transform を持ち、Undo で戻す。回転と不均一な拡大が重なって保てないときは、Unity と同じく近い値にする |
| Editor.Core | `Hierarchy/HierarchyDrop.cs` | `HierarchyDrop`、`DropPosition` | `CanDrop(sources, target, position)` と `Drop(...)`。`position` は行の上（前の兄弟になる）、行の中（最後の子になる）、行の下（次の兄弟になる）、何も無い所（根の最後）。自分自身と自分の子孫の中へは落とせない。複数を落とすときは、選んだ順ではなく Hierarchy の上からの並び順を保ち、`CompositeCommand`（FR-EDT-08）で 1 回の Undo にする |
| Editor | `Hierarchy/HierarchyPanel.xaml.cs`（変える） | ドラッグの開始と、落とす位置の判定 | 行のドラッグを `DragDrop.DoDragDrop` で始め、落とす所の行と、行の中のマウスの高さから `DropPosition` を決めて `HierarchyDrop` を呼ぶ。落とせない所では禁止のカーソルを出す |

- 送信は、データの変更から FR-EDT-03 が作る。親子とローカルの Transform の変更は、1 つのエンティティでも `Reparent` と `SetFields` を 1 つの `Batch` にする（複数なら全部を 1 つの `Batch`）。ランタイムが止まっていても移動と Undo はできる（U-12）。

### 手順

1. `ReparentCommand` の往復のテスト（下の 1、2、6）を先に書き、作る。
2. `HierarchyDrop` のテスト（下の 3〜5、7）を先に書き、作る。
3. `HierarchyPanel` にドラッグの扱いを足す。
4. `Tests\RunTests.bat` を Debug と Release で通す。

### テストコード（`Tests/Editor.Tests/Hierarchy/`）

```csharp
// HierarchyDropTests.cs
public sealed class HierarchyDropTests
{
    [Fact]
    public void DroppingIntoARowMakesTheLastChildAndUndoRestores()  // 1
    {
        var (document, ids) = TestScenes.Tree("Root(A,B(B1))");
        var stack = new UndoStack();
        new HierarchyDrop(document, stack).Drop([ids["A"]], ids["B"], DropPosition.Inside);
        Assert.Equal([ids["B1"], ids["A"]], document.Children(ids["B"]));
        stack.Undo();
        Assert.Equal([ids["A"], ids["B"]], document.Children(ids["Root"]));
        stack.Redo();
        Assert.Equal(ids["B"], document.Parent(ids["A"]));
    }

    [Fact]
    public void DroppingAboveARowReordersSiblings()  // 2
    {
        var (document, ids) = TestScenes.Tree("Root(A,B,C)");
        var stack = new UndoStack();
        new HierarchyDrop(document, stack).Drop([ids["C"]], ids["A"], DropPosition.Above);
        Assert.Equal([ids["C"], ids["A"], ids["B"]], document.Children(ids["Root"]));
        stack.Undo();
        Assert.Equal([ids["A"], ids["B"], ids["C"]], document.Children(ids["Root"]));
    }

    [Fact]
    public void MovingSeveralEntitiesIsOneUndo()  // 3
    {
        var (document, ids) = TestScenes.Tree("Root(A,B,C(C1))");
        var stack = new UndoStack();
        new HierarchyDrop(document, stack).Drop([ids["A"], ids["B"]], ids["C"], DropPosition.Inside);
        Assert.Equal(1, stack.UndoCount);
        stack.Undo();
        Assert.Equal([ids["A"], ids["B"], ids["C"]], document.Children(ids["Root"]));
    }

    [Fact]
    public void CannotDropIntoItselfOrItsDescendant()  // 4
    {
        var (document, ids) = TestScenes.Tree("Root(A(A1))");
        var drop = new HierarchyDrop(document, new UndoStack());
        Assert.False(drop.CanDrop([ids["A"]], ids["A"], DropPosition.Inside));
        Assert.False(drop.CanDrop([ids["A"]], ids["A1"], DropPosition.Inside));
    }

    [Fact]
    public void MoveIsSentAsReparentAndManyAsOneBatch()  // 5
    {
        var channel = new FakeRuntimeChannel(connected: true);   // FR-EDT-05 の送信先の偽物
        var (document, ids) = TestScenes.Tree("Root(A,B,C)");
        using var builder = new EditCommandBuilder(document, channel);  // FR-EDT-03。SceneDocument.Changed（FR-ECS-06）を受けて送る
        new HierarchyDrop(document, new UndoStack()).Drop([ids["A"], ids["B"]], ids["C"], DropPosition.Inside);
        Assert.Single(channel.Sent<Batch>());
    }

    [Fact]
    public void ReparentKeepsTheWorldTransform()  // 6
    {
        // Root(A, B)。B は位置 (10, 0, 0)、Y 軸 90 度、拡大 2。A は位置 (1, 0, 0)
        // A を B の中へ → A のワールドの位置・回転・拡大は (1, 0, 0)、0 度、1 のまま（1e-5 以内）。ローカルは B から見た値
        // Undo → A のローカルの Transform は元の値に戻る
    }

    [Fact]
    public void SeveralEntitiesKeepTheHierarchyOrderNotTheSelectionOrder()  // 7
    {
        var (document, ids) = TestScenes.Tree("Root(A,B,C(C1))");
        new HierarchyDrop(document, new UndoStack()).Drop([ids["B"], ids["A"]], ids["C"], DropPosition.Inside);
        Assert.Equal([ids["C1"], ids["A"], ids["B"]], document.Children(ids["C"]));
    }
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. Undo できる | `HierarchyDropTests`（コマンドの C# テスト） | `Build/test-log.txt` の xUnit の結果 |
| （規約）C# の警告 0 | `RunTests.bat` の C# のビルド | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。
- 画面で行をドラッグして親子と並びが変わり、Scene View の物が動かないことは、スクリーンショットを証拠に残す（L3 の代わりにはしない）。

### 実装で確かめること

- 仮想化した `ListBox`（FR-HIE-01）の上で、ドラッグ中に端へ近づいたとき自動で巻き取り（スクロール）が効くか。効かなければ、ドラッグ中の端の判定を足す。
- 行の中のマウスの高さで「上・中・下」を分ける境目は、使ってみて決める（上下の 4 分の 1 ずつを上と下にする所から始める）。
- 回転と不均一な拡大が重なったときの「近い値」の出し方を、ランタイムの Transform システム（FR-ECS-02）の行列の分解と同じにできるか。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 親を変えたときは、Unity と同じく、ワールドの位置・回転・拡大を保ち、ローカルの値を計算し直す（`TransformView` を使い、`SetFields` と `Reparent` を 1 つの `Batch` にする）。回転と不均一な拡大が重なって保てないときは、Unity と同じく近い値にする。
2. 複数を落としたときは、選んだ順ではなく、Hierarchy の上からの並び順を保って落とす。
