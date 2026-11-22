# FR-HIE-04 リネーム・複製・削除

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [24_Hierarchy](../../仕様書/エディタ/24_Hierarchy.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[24_Hierarchy](../../仕様書/エディタ/24_Hierarchy.md) §2、S-04 の Rename / Duplicate / Delete）、U-04（エディタが GUID を発番する。削除しても再利用せず、Undo で同じ ID を戻す）、Q-EDT-12（テキストは確定で 1 回、複数選択の削除は 1 回）、[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) のメッセージの一覧（`DestroyEntity` は子孫も消える、`Batch` は 1 つの `seq`）から作った。Undo は FR-EDT-08、選択は FR-EDT-10、行は FR-HIE-01、ショートカットは FR-EDT-07、メニューは FR-EDT-05 のもの。

### 受け入れ条件（仕様書のまま）

1. Undo できる。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Undo/SetFieldsCommand.cs`（FR-EDT-08） | — | リネームは `EntityInfo` の名前の `SetFieldsCommand`（`EntityInfoView`。FR-ECS-06） |
| Editor.Core | `Undo/DuplicateEntitiesCommand.cs` | `SDEngine.Editor.Core.Undo.DuplicateEntitiesCommand` | 選んだエンティティを子孫ごと写す。写したものには新しい GUID を発番し、元のすぐ後ろの兄弟に入れる。Undo で写したものを消す（Redo では同じ GUID で作り直す） |
| Editor.Core | `Undo/DeleteEntitiesCommand.cs` | `DeleteEntitiesCommand` | 選んだエンティティを子孫ごと消す。消す前に、子孫を含む全員のコンポーネント、親、兄弟の中の位置を写しておき、Undo で同じ GUID のまま同じ場所に作り直す。選んだものの中に親子が混ざっていたら、親の分だけで消す |
| Editor.Core | `Hierarchy/HierarchyCommands.cs` | `RenameCommand`（F2・ダブルクリック）、`DuplicateCommand`（Ctrl+D）、`DeleteCommand`（Delete） | 今の選択（`SelectionService`）に対して動く `ICommand`。ショートカット（FR-EDT-07 の `ShortcutMap`）、Edit メニュー（FR-EDT-05）、右クリックのメニューの 3 か所から同じものを呼ぶ。複数選択の削除と複製は 1 回の Undo |
| Editor.Core | `Hierarchy/HierarchyRowViewModel.cs`（変える） | `IsEditing`、`EditingName`、`CommitRename()`、`CancelRename()` | 行の中の名前の入力。Enter かフォーカスが外れたら確定して 1 回の Undo（Q-EDT-12） |
| Editor | `Panels/HierarchyPanel.xaml`（変える） | 名前の入力欄、右クリックのメニュー | 行のテンプレートに入力欄を足す。右クリックのメニューに Rename（F2）、Duplicate（Ctrl+D）、Delete（Del）を置く（S-04 の下の段。上の作成の段は FR-HIE-03 で足す） |

- 送信は、データの変更から FR-EDT-03 が作る（複製と複数の削除は 1 つの `Batch`）。ランタイムが止まっていても使える（U-12）。
- 削除で消えたものは、選択からも外れる（FR-EDT-10 の `SelectionPruner`）。

### 手順

1. リネームの往復のテスト（下の 1）を書き、行の入力をつくる。
2. `DuplicateEntitiesCommand` のテスト（下の 2、3）を先に書き、作る。
3. `DeleteEntitiesCommand` のテスト（下の 4、5）を先に書き、作る。
4. `HierarchyCommands` を作り、`ShortcutMap`、Edit メニュー、右クリックのメニューにつなぐ。FR-EDT-05、FR-EDT-07 のテストに行を足す。
5. `Tests\RunTests.bat` を Debug と Release で通す。

### テストコード（`Tests/Editor.Tests/Hierarchy/`）

```csharp
public sealed class RenameDuplicateDeleteTests
{
    [Fact]
    public void RenameIsOneUndoAfterCommit()  // 1
    {
        var (document, ids) = TestScenes.Tree("Root(Cube)");
        var stack = new UndoStack();
        var hierarchy = new HierarchyViewModel(document, new SelectionService(), stack);
        var row = hierarchy.Row(ids["Cube"]);
        row.BeginRename();
        row.EditingName = "Box";
        row.EditingName = "Box2";                    // 入力中は積まない
        row.CommitRename();
        Assert.Equal(1, stack.UndoCount);
        stack.Undo();
        Assert.Equal("Cube", document.EntityInfo(ids["Cube"]).Name);
    }

    [Fact]
    public void DuplicateCopiesTheSubtreeWithNewIdsRightAfterTheOriginal()  // 2
    {
        var (document, ids) = TestScenes.Tree("Root(A(A1),B)");
        var stack = new UndoStack();
        stack.Execute(DuplicateEntitiesCommand.Create(document, [ids["A"]]));
        var children = document.Children(ids["Root"]);
        Assert.Equal(3, children.Count);
        var copy = children[1];
        Assert.NotEqual(ids["A"], copy);
        Assert.Single(document.Children(copy));      // A1 の写しを持つ
        Assert.NotEqual(ids["A1"], document.Children(copy)[0]);
    }

    [Fact]
    public void UndoOfDuplicateRemovesAllCopies() { /* Undo → Root の子は A、B に戻り、写しの GUID はどれも無い */ }  // 3

    [Fact]
    public void UndoOfDeleteRestoresTheSameIdsAtTheSamePlace()  // 4
    {
        var (document, ids) = TestScenes.Tree("Root(A,B(B1),C)");
        var before = SceneJson.Write(document);
        var stack = new UndoStack();
        stack.Execute(DeleteEntitiesCommand.Create(document, [ids["B"]]));
        Assert.False(document.Contains(ids["B1"]));
        stack.Undo();
        Assert.Equal(before, SceneJson.Write(document));   // GUID、親、並び、コンポーネントまで同じ
    }

    [Fact]
    public void DeletingSeveralSelectedEntitiesIsOneUndo() { /* A と C を消す → UndoCount = 1、Undo で両方戻る */ }  // 5
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. Undo できる（リネーム、複製、削除） | `RenameDuplicateDeleteTests` | `Build/test-log.txt` の xUnit の結果 |
| （規約）C# の警告 0 | `RunTests.bat` の C# のビルド | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 実装で確かめること

- 仮想化で行が使い回されても、入力中の行（`IsEditing`）の入力欄が別の行に移らないこと。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **複製したものの名前。** 仕様書に無い。おすすめ: Unity と同じく、同じ兄弟の中で重ならないよう `Cube (1)`、`Cube (2)` と番号を付ける。
2. **複製と削除のあとの選択。** おすすめ: 複製したら写したものを選ぶ。削除したら選択を空にする（Unity と同じ）。
3. **写した子孫の中を指すエンティティの参照。** コンポーネントがエンティティを参照する型（型情報の参照の種類「エンティティ」。FR-EDT-02）のとき、写した中を指す参照を写しのほうへ付け替えるか。おすすめ: Unity と同じく、写した木の中を指すものは写しへ付け替え、外を指すものはそのまま。
4. **名前の入力の Esc と、空の名前。** おすすめ: Esc は入力を取りやめて元の名前に戻す（Undo に積まない）。空の名前もそのまま受ける（Unity と同じ）。
