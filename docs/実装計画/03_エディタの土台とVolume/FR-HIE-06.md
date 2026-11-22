# FR-HIE-06 Hierarchy の検索

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [24_Hierarchy](../../仕様書/エディタ/24_Hierarchy.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[24_Hierarchy](../../仕様書/エディタ/24_Hierarchy.md) §2、3.4 節の「検索の絞り込み方」）、D-SCOPE-12（名前の一部と、種類（`t:Light` など）で絞り込む）、D-ECS-08（エディタはコンポーネントを型の名前で持つ）、D-CNV-06（Unity と同じ名前のコンポーネント）から作った。行は FR-HIE-01、選択は FR-EDT-10。FR-HIE-01 の受け入れ条件の「検索が 100 ms 以下」も、ここで確かめる。

### 受け入れ条件（仕様書のまま）

1. 絞り込み結果の ViewModel テスト（名前、種類、両方）。
2. ViewModel テスト: 検索を消したあと、選択エンティティの祖先がすべて展開されている。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| Editor.Core | `Hierarchy/HierarchySearchQuery.cs` | `SDEngine.Editor.Core.Hierarchy.HierarchySearchQuery` | 検索ボックスの文字を、名前の語と種類の語（`t:` で始まる語）に分ける。`Matches(EntityData)` は、名前の語を名前に含み、種類の語のコンポーネントを持つときに真。語の区切り、大文字と小文字、種類の一致の仕方は「確認したいこと」の 1〜3 |
| Editor.Core | `Hierarchy/HierarchyViewModel.cs`（変える） | `SearchText` | 空でないあいだは、当てはまるエンティティだけを `VisibleRows` に出す（出し方は「確認したいこと」の 4）。空に戻したら、ツリーに戻し、選択したエンティティの祖先をすべて展開する（D-SCOPE-12）。検索中にデータが変わったら、結果を出し直す |
| Editor | `Panels/HierarchyPanel.xaml`（変える） | 検索欄 | 作成メニューの場所の右に置く（S-01）。AutomationId は `HierarchySearch` |

- 検索はエディタのデータだけで行う（ランタイムが止まっていても使える。D-SCOPE-12 の理由）。

### 手順

1. `HierarchySearchQuery` のテスト（下の 1〜3）を先に書き、作る。
2. `HierarchyViewModel.SearchText` のテスト（下の 4、5）を先に書き、作る。
3. 時間のテスト（下の 6）を、FR-HIE-01 の大きな階層で通す。
4. 検索欄を置く。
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
    public void NameAndTypeTogether()  // 3（組み合わせの書き方は「確認したいこと」の 1）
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
    public void SearchingTheLargeHierarchyTakesAtMost100Ms()  // 6（FR-HIE-01 の受け入れ条件の検索）
    {
        var document = TestScenes.Load(TestPaths.LargeHierarchy);
        var hierarchy = new HierarchyViewModel(document, new SelectionService());
        var elapsed = Measure.Milliseconds(() => hierarchy.SearchText = "Spine");
        Assert.True(elapsed <= 100, $"search {elapsed} ms");
    }
}
```

- `TestScenes.Tree` の `[Light]` は、そのコンポーネントを持たせる書き方（テスト用の小さな書式）。
- 時間の測り方は FR-HIE-01 の「確認したいこと」の 4 と同じにする。
- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 名前、種類、両方の絞り込み | `HierarchySearchTests` の 1〜3 | `Build/test-log.txt` の xUnit の結果 |
| 2. 検索を消すと祖先が展開される | `HierarchySearchTests` の 4 | 同上 |
| （FR-HIE-01）検索が 100 ms 以下 | `HierarchySearchTests` の 6 | 同上。測った値を [実装で確定すること](../../仕様書/実装で確定すること.md) の規模の行に記録する |
| （規約）C# の警告 0 | `RunTests.bat` の C# のビルド | `Build/test-results.txt` |

- 動作検証は、実装とは別のエージェントが、上の表の確かめ方をそのまま実行して行う（[development-rules](../../development-rules.md) §3）。

### 実装で確かめること

- 1 文字打つごとに検索し直しても、数百行で入力が引っかからないこと（100 ms 以下なら、入力の間引きは足さない）。

### 確認したいこと（決まるまで作業の計画に書かない）

1. **名前と種類を両方使うときの書き方。** おすすめ: 空白で区切った語をすべて満たすもの（`t:Light La` は「Light を持ち、名前に La を含む」）。名前に空白を含めて探すときは、語ごとに含むかを見る。
2. **大文字と小文字。** おすすめ: 区別しない（Unity と同じ）。
3. **`t:` の種類の一致の仕方。** おすすめ: コンポーネントの型の名前と、大文字と小文字を区別せずに完全一致（`t:Light` は `Light` を持つもの）。前方一致にはしない。
4. **検索中の出し方。** 仕様書は「エンティティだけを一覧に出す」と書く。おすすめ: Unity と同じく、当てはまるものだけを字下げなしの平らな一覧で出す（祖先の行は出さない）。一覧の中でも選択と、リネームなどの操作はできる。
