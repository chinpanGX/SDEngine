# FR-HIE-02 Hierarchy のドラッグ＆ドロップ

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [24_Hierarchy](../../仕様書/エディタ/24_Hierarchy.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[24_Hierarchy](../../仕様書/エディタ/24_Hierarchy.md) §2、3.4 節の「UI 自動化に載せる操作」）、Q-ECS-05（親と、並び順を持つ子のリスト）、D-EDT-10、Q-EDT-12（複数選択の操作は 1 回の Undo）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) の「編集の流れ」とメッセージの一覧（`Reparent{guid, parent, index}`、`Batch` は 1 つの `seq`）から作った。Undo は FR-EDT-08、行の並びは FR-HIE-01、送信は FR-EDT-03 の `EditCommandBuilder`。

Project から Hierarchy へのドロップ（FR-PRJ-02）は 05 で作る。この要件は Hierarchy の中の移動だけ。UI 自動化には載せず、コマンドの C# テストで確かめる（3.4 節）。

### 受け入れ条件（仕様書のまま）

1. Undo できる（コマンドの C# テスト）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Undo/ReparentCommand.cs` | `SDEngine.Editor.Core.Undo.ReparentCommand` | 1 つのエンティティの親と兄弟の中の位置を変える。前の親と位置を持ち、Undo で戻す |
| Editor.Core | `Hierarchy/HierarchyDrop.cs` | `HierarchyDrop`、`DropPosition` | `CanDrop(sources, target, position)` と `Drop(...)`。`position` は行の上（前の兄弟になる）、行の中（最後の子になる）、行の下（次の兄弟になる）、何も無い所（根の最後）。自分自身と自分の子孫の中へは落とせない。複数を落とすときは、`CompositeCommand`（FR-EDT-08）で 1 回の Undo にする |
| Editor | `Panels/HierarchyPanel.xaml.cs`（変える） | ドラッグの開始と、落とす位置の判定 | 行のドラッグを `DragDrop.DoDragDrop` で始め、落とす所の行と、行の中のマウスの高さから `DropPosition` を決めて `HierarchyDrop` を呼ぶ。落とせない所では禁止のカーソルを出す |

- 親子の変更の送信は、データの変更から FR-EDT-03 が `Reparent`（複数なら `Batch`）を作る。ランタイムが止まっていても移動と Undo はできる（U-12）。
- 親を変えたときに Transform の値をどうするか（ワールドの位置を保つか）は「確認したいこと」の 1。決まってから、`ReparentCommand` に足す。

### 手順

1. `ReparentCommand` の往復のテスト（下の 1、2）を先に書き、作る。
2. `HierarchyDrop` のテスト（下の 3〜5）を先に書き、作る。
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
        var sink = new FakeChangeSink();                       // FR-EDT-03 の送信先の偽物
        var (document, ids) = TestScenes.Tree("Root(A,B,C)", sink);
        new HierarchyDrop(document, new UndoStack()).Drop([ids["A"], ids["B"]], ids["C"], DropPosition.Inside);
        Assert.Single(sink.Sent<Batch>());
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
- 画面で行をドラッグして親子と並びが変わることは、スクリーンショットを証拠に残す（L3 の代わりにはしない）。

### 実装で確かめること

- 仮想化した `ListBox`（FR-HIE-01）の上で、ドラッグ中に端へ近づいたとき自動で巻き取り（スクロール）が効くか。効かなければ、ドラッグ中の端の判定を足す。
- 行の中のマウスの高さで「上・中・下」を分ける境目は、使ってみて決める（上下の 4 分の 1 ずつを上と下にする所から始める）。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **親を変えたときに、ワールドの位置を保つか。** 仕様書に無い。おすすめ: Unity と同じく、ワールドの位置・回転・拡大を保ち、ローカルの値を計算し直す（Transform の手書きの窓口 `TransformView` を使い、`SetFields` と `Reparent` を 1 つの `Batch` にする）。回転と不均一な拡大が重なって保てないときは、Unity と同じく近い値にする。
2. **複数を落としたときの並び順。** おすすめ: 選んだ順ではなく、Hierarchy の上からの並び順を保って落とす。
