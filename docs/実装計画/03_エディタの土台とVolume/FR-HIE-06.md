# FR-HIE-06 Hierarchy の検索

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [24_Hierarchy](../../仕様書/エディタ/24_Hierarchy.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[24_Hierarchy](../../仕様書/エディタ/24_Hierarchy.md) §2、3.4 節の「検索の絞り込み方」）、D-SCOPE-12（名前の一部と、種類（`t:Light` など）で絞り込む）、D-ECS-08（エディタはコンポーネントを型の名前で持つ）、D-CNV-06（Unity と同じ名前のコンポーネント）、D-ENG-52、D-PH-20（FR-HIE-01 の最小の検索を広げる）から作った。行と、名前の部分一致だけの最小の検索（`HierarchySearchQuery`、`SearchText`）は FR-HIE-01、選択は `SelectionService`（FR-INS-01 で作る最小の形。FR-EDT-10 が広げる。D-PH-17）。どちらも表で前にある。FR-HIE-01 の受け入れ条件の「検索が 100 ms 以下」は FR-HIE-01 で確かめた（D-PH-20）。ここでは、広げた検索でも 100 ms 以下のままかを、同じテストでもう一度確かめる。

### 受け入れ条件（仕様書のまま）

1. 絞り込み結果の ViewModel テスト（名前、種類、両方）。
2. ViewModel テスト: 検索を消したあと、選択エンティティの祖先がすべて展開されている。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Hierarchy/HierarchySearchQuery.cs`（FR-HIE-01 の最小の形を広げる） | `SDEngine.Editor.Core.Hierarchy.HierarchySearchQuery` | 検索ボックスの文字を空白で語に分け、名前の語と種類の語（`t:` で始まる語）にする。`Matches(EntityData)` は、すべての語を満たすときに真: 名前の語は名前に含む（大文字と小文字を区別しない）、種類の語はその名前のコンポーネントを持つ（型の名前と、大文字と小文字を区別せずに完全一致。前方一致にはしない） |
| Editor.Core | `Hierarchy/HierarchyViewModel.cs`（変える） | `SearchText`（FR-HIE-01 の最小の形を広げる） | 空でないあいだは、当てはまるエンティティだけを、字下げなしの平らな一覧で `VisibleRows` に出す（祖先の行は出さない。Unity と同じ）。一覧の中でも選択と、リネームなどの操作はできる。空に戻したら、ツリーに戻し、選択したエンティティの祖先をすべて展開する（D-SCOPE-12）。検索中にデータが変わったら、結果を出し直す |
| Editor | `Hierarchy/HierarchyPanel.xaml`（FR-HIE-01 で置いたもの） | 検索欄 | 作成メニューの場所の右（S-01）。AutomationId は `HierarchySearch`（FR-HIE-01 で付けていなければ付ける） |

- 検索はエディタのデータだけで行う（ランタイムが止まっていても使える。D-SCOPE-12 の理由）。
- 名前に空白を含めて探すときは、語ごとに含むかを見る（`Main Cam` は「Main」と「Cam」の両方を含むもの）。

### 手順

1. `HierarchySearchQuery` のテスト（下の 1〜3、7、8）を先に書き、作る。
2. `HierarchyViewModel.SearchText` のテスト（下の 4、5、9）を先に書き、作る。
3. 時間のテスト（下の 6）を、FR-HIE-01 の大きな階層で通す。
4. 検索欄は FR-HIE-01 で置いたものを使う（D-PH-20）。
5. `Tests\RunTests.bat` を Debug と Release で通す。

### テストコード（`Tests/Editor.Tests/Hierarchy/HierarchySearchTests.cs`）

```csharp
public sealed class HierarchySearchTests
{
    private static (SceneDocument, IReadOnlyDictionary<string, EntityId>) Scene() =>
        TestScenes.Tree("Root(Main Camera[Camera], Sun[Light], Environment(Floor, Lamp[Light]))");

    [Fact]
    public void NamePartFiltersByName()  // 1
    {
        var (document, ids) = Scene();
        var hierarchy = new HierarchyViewModel(document, new SelectionService()) { SearchText = "am" };
        Assert.Equal([ids["Main Camera"], ids["Lamp"]], hierarchy.ResultIds());
    }

    [Fact]
    public void TypeTermFiltersByComponent()  // 2
    {
        var (document, ids) = Scene();
        var hierarchy = new HierarchyViewModel(document, new SelectionService()) { SearchText = "t:Light" };
        Assert.Equal([ids["Sun"], ids["Lamp"]], hierarchy.ResultIds());
    }

    [Fact]
    public void NameAndTypeTogether()  // 3（空白で区切った語をすべて満たすもの）
    {
        var (document, ids) = Scene();
        var hierarchy = new HierarchyViewModel(document, new SelectionService()) { SearchText = "t:Light La" };
        Assert.Equal([ids["Lamp"]], hierarchy.ResultIds());
    }

    [Fact]
    public void ClearingTheSearchExpandsAllAncestorsOfTheSelection()  // 4（受け入れ条件 2）
    {
        var (document, ids) = TestScenes.Tree("Root(A(B(C)),D)");
        var selection = new SelectionService();
        var hierarchy = new HierarchyViewModel(document, selection);
        hierarchy.CollapseAll();
        hierarchy.SearchText = "C";
        hierarchy.Click(ids["C"], ClickModifiers.None);
        hierarchy.SearchText = "";
        Assert.All([ids["Root"], ids["A"], ids["B"]], id => Assert.True(hierarchy.Row(id).IsExpanded));
        Assert.Contains(hierarchy.VisibleRows, row => row.Id == ids["C"]);
    }

    [Fact]
    public void ResultsFollowDataChanges() { /* 検索中に名前を変える → 結果に入る、外れる */ }  // 5

    [Fact]
    public void SearchingTheLargeHierarchyTakesAtMost100Ms()  // 6（広げた検索でも FR-HIE-01 の 100 ms を保つ）
    {
        var document = TestScenes.Load(TestPaths.LargeHierarchy);       // Tests/Data/Hierarchy/LargeHierarchy.scene
        var hierarchy = new HierarchyViewModel(document, new SelectionService());
        var elapsed = Measure.Milliseconds(() => { hierarchy.SearchText = "Spine"; hierarchy.SearchText = ""; });
        Assert.True(elapsed <= 100, $"search {elapsed} ms");
    }

    [Fact]
    public void SearchIgnoresCase() { /* "MAIN" と "t:light" でも同じ結果 */ }  // 7

    [Fact]
    public void TypeTermIsAnExactMatchNotAPrefix() { /* "t:Lig" → 結果は空 */ }  // 8

    [Fact]
    public void ResultsAreAFlatListWithoutAncestors()  // 9
    {
        var (document, ids) = Scene();
        var hierarchy = new HierarchyViewModel(document, new SelectionService()) { SearchText = "Lamp" };
        Assert.Equal([ids["Lamp"]], hierarchy.VisibleRows.Select(row => row.Id));   // Environment の行は出ない
        Assert.All(hierarchy.VisibleRows, row => Assert.Equal(0, row.Depth));
    }
}
```

- `TestScenes.Tree` の `[Light]` は、そのコンポーネントを持たせる書き方（テスト用の小さな書式）。
- `ResultIds()` は検索中の `VisibleRows` の ID の並び（シーンの行は出さない）。
- 時間の測り方は FR-HIE-01 と同じ（`Measure.Milliseconds`。1 回目を捨て、続く 5 回の最大値）。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 名前、種類、両方の絞り込み | `HierarchySearchTests` の 1〜3、7〜9 | `Build/test-log.txt` の xUnit の結果 |
| 2. 検索を消すと祖先が展開される | `HierarchySearchTests` の 4 | 同上 |
| （FR-HIE-01 の再確認）広げた検索でも 100 ms 以下 | `HierarchySearchTests` の 6 | 同上。測った値を [実装で確定すること](../../仕様書/実装で確定すること.md) の規模の行に記録する |
| （規約）C# の警告 0 | `RunTests.bat` の C# のビルド | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 実装で確かめること

- 1 文字打つごとに検索し直しても、数百行で入力が引っかからないこと（100 ms 以下なら、入力の間引きは足さない）。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 名前と種類を両方使うときは、空白で区切った語をすべて満たすもの（`t:Light La` は「Light を持ち、名前に La を含む」）。名前に空白を含めて探すときは、語ごとに含むかを見る。
2. 大文字と小文字は区別しない（Unity と同じ）。
3. `t:` の種類は、コンポーネントの型の名前と、大文字と小文字を区別せずに完全一致（`t:Light` は `Light` を持つもの）。前方一致にはしない。
4. 検索中は、Unity と同じく、当てはまるものだけを字下げなしの平らな一覧で出す（祖先の行は出さない）。一覧の中でも選択と、リネームなどの操作はできる。
