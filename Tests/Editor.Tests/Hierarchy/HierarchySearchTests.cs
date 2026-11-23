using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Layout;
using Xunit;
using Xunit.Abstractions;

namespace SDEngine.Editor.Tests;

/// <summary>Hierarchy の検索（FR-HIE-06）。名前の一部、種類（<c>t:</c>）、空白で区切った語、検索を消したときの展開。</summary>
public sealed class HierarchySearchTests(ITestOutputHelper output)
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
        Assert.All([ids["Root"], ids["A"], ids["B"]], id => Assert.True(hierarchy.FindRow(id)!.IsExpanded));
        Assert.Contains(hierarchy.VisibleRows, row => row.Id == ids["C"]);
    }

    [Fact]
    public void ResultsFollowDataChanges()  // 5
    {
        var (document, ids) = Scene();
        var hierarchy = new HierarchyViewModel(document, new SelectionService()) { SearchText = "t:Light La" };
        Assert.Equal([ids["Lamp"]], hierarchy.ResultIds());

        TestScenes.Rename(document, ids["Sun"], "Large Sun");   // 名前を変える → 結果に入る
        Assert.Equal([ids["Sun"], ids["Lamp"]], hierarchy.ResultIds());

        TestScenes.Rename(document, ids["Lamp"], "Torch");      // 外れる
        Assert.Equal([ids["Sun"]], hierarchy.ResultIds());

        document.RemoveComponent(ids["Sun"], "Light");          // 種類が変わる → 外れる
        Assert.Empty(hierarchy.ResultIds());

        document.AddComponent(ids["Sun"], ComponentData.CreateDefault(SampleScenes.LoadSchema(), "Light"));   // 戻る
        Assert.Equal([ids["Sun"]], hierarchy.ResultIds());

        var created = TestScenes.AddChild(document, ids["Floor"], "Lantern");   // 新しい行（Light を持たない）は入らない
        Assert.DoesNotContain(created, hierarchy.ResultIds());
    }

    [Fact]
    public void SearchingTheLargeHierarchyTakesAtMost100Ms()  // 6（広げた検索でも FR-HIE-01 の 100 ms を保つ）
    {
        var document = TestScenes.Load(TestPaths.LargeHierarchy);
        var hierarchy = new HierarchyViewModel(document, new SelectionService());
        var results = new List<int>();
        var elapsed = Measure.Milliseconds(() =>
        {
            hierarchy.SearchText = "t:Transform Spine";
            results.Add(hierarchy.VisibleRows.Count);
            hierarchy.SearchText = "";
        });
        Assert.All(results, count => Assert.True(count > 0, $"結果が空: {count}"));
        output.WriteLine($"search {elapsed:F2} ms");   // 成功したときも測った値を出す（実装で確定することへ記録する）
        Assert.True(elapsed <= 100, $"search {elapsed} ms");
    }

    [Fact]
    public void SearchIgnoresCase()  // 7
    {
        var (document, ids) = Scene();
        var hierarchy = new HierarchyViewModel(document, new SelectionService()) { SearchText = "MAIN" };
        Assert.Equal([ids["Main Camera"]], hierarchy.ResultIds());
        hierarchy.SearchText = "T:LIGHT";
        Assert.Equal([ids["Sun"], ids["Lamp"]], hierarchy.ResultIds());
        hierarchy.SearchText = "t:light";
        Assert.Equal([ids["Sun"], ids["Lamp"]], hierarchy.ResultIds());
    }

    [Fact]
    public void TypeTermIsAnExactMatchNotAPrefix()  // 8
    {
        var (document, _) = Scene();
        var hierarchy = new HierarchyViewModel(document, new SelectionService()) { SearchText = "t:Lig" };
        Assert.Empty(hierarchy.ResultIds());
    }

    [Fact]
    public void ResultsAreAFlatListWithoutAncestors()  // 9
    {
        var (document, ids) = Scene();
        var hierarchy = new HierarchyViewModel(document, new SelectionService()) { SearchText = "Lamp" };
        Assert.Equal([ids["Lamp"]], hierarchy.ResultIds());   // Environment の行は出ない
        Assert.All(hierarchy.VisibleRows, row => Assert.Equal(0, row.Depth));
    }

    [Fact]
    public void NameWithSpacesMatchesEachWordSeparately()
    {
        var (document, ids) = Scene();
        var hierarchy = new HierarchyViewModel(document, new SelectionService()) { SearchText = "Main Cam" };
        Assert.Equal([ids["Main Camera"]], hierarchy.ResultIds());
        hierarchy.SearchText = "Cam Main";   // 語の順は問わない
        Assert.Equal([ids["Main Camera"]], hierarchy.ResultIds());
        hierarchy.SearchText = "  Main   Cam  ";   // 余分な空白は無視
        Assert.Equal([ids["Main Camera"]], hierarchy.ResultIds());
    }

    [Fact]
    public void BlankSearchShowsTheTree()
    {
        var (document, ids) = Scene();
        var hierarchy = new HierarchyViewModel(document, new SelectionService()) { SearchText = "   " };
        Assert.Equal(1, hierarchy.VisibleRows.Single(row => row.Id == ids["Environment"]).Depth);
    }

    [Fact]
    public void SelectionAndRenameWorkInsideTheResultList()
    {
        var (document, ids) = Scene();
        var selection = new SelectionService();
        var hierarchy = new HierarchyViewModel(document, selection, new UndoStack()) { SearchText = "t:Light" };
        hierarchy.Click(ids["Lamp"], ClickModifiers.None);
        Assert.Equal([ids["Lamp"]], selection.Selected);
        hierarchy.BeginRename(ids["Lamp"]);
        Assert.True(hierarchy.FindRow(ids["Lamp"])!.IsEditing);
    }

    [Theory]
    [InlineData("Camera", "cam", true)]
    [InlineData("Camera", "CAMERA", true)]
    [InlineData("Camera", "x", false)]
    [InlineData("Camera", "", true)]
    [InlineData("Camera", "t:Camera", true)]
    [InlineData("Camera", "t:Light", false)]
    [InlineData("Camera", "t:Cam", false)]
    [InlineData("Camera", "t:camera main", true)]
    [InlineData("Camera", "t:camera sun", false)]
    [InlineData("Camera", "t:", true)]   // 種類の語が空なら、絞らない
    public void QueryMatchesNameAndType(string component, string text, bool expected)
    {
        var (document, ids) = TestScenes.Tree($"Main Camera[{component}]");
        var entity = document.Find(ids["Main Camera"])!;
        var query = new HierarchySearchQuery(text);
        Assert.Equal(expected, query.Matches(entity));
        Assert.Equal(string.IsNullOrWhiteSpace(text), query.IsEmpty);
    }

    [Fact]
    public void SearchShowsNoSceneRowAndIsEmptyWithoutMatches()
    {
        var (document, ids) = Scene();
        var hierarchy = new HierarchyViewModel(document, new SelectionService()) { SearchText = "Lamp" };
        Assert.Equal([ids["Lamp"]], hierarchy.VisibleRows.Select(row => row.Id));
        hierarchy.SearchText = "zzz";
        Assert.Empty(hierarchy.VisibleRows);
        hierarchy.SearchText = "";
        Assert.True(hierarchy.VisibleRows[0].IsSceneRow);
    }

    [Fact]
    public void RenameAndActiveChangedTogetherStillRefreshResults()
    {
        var (document, ids) = Scene();
        var hierarchy = new HierarchyViewModel(document, new SelectionService()) { SearchText = "t:Light La" };
        Assert.Equal([ids["Lamp"]], hierarchy.ResultIds());

        document.SetFields(ids["Sun"], EntityInfoView.TypeName,
            [("isActive", System.Text.Json.Nodes.JsonValue.Create(false)), ("name", System.Text.Json.Nodes.JsonValue.Create("Lamp 2"))]);
        Assert.Equal([ids["Sun"], ids["Lamp"]], hierarchy.ResultIds());
        Assert.Equal("Lamp 2", hierarchy.VisibleRows.First(row => row.Id == ids["Sun"]).Name);
        Assert.False(hierarchy.VisibleRows.First(row => row.Id == ids["Sun"]).IsActive);
    }
}

internal static class HierarchySearchTestExtensions
{
    /// <summary>検索中の <see cref="HierarchyViewModel.VisibleRows"/> のエンティティの ID（シーンの行は出ないことも確かめる）。</summary>
    public static IReadOnlyList<EntityId> ResultIds(this HierarchyViewModel hierarchy)
    {
        Assert.DoesNotContain(hierarchy.VisibleRows, row => row.IsSceneRow);   // 検索中はシーンの行も出ない
        return [.. hierarchy.VisibleRows.Select(row => row.Id)];
    }
}
