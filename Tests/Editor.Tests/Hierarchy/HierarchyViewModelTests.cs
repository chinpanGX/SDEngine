using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Tests.Layout;
using Xunit;
using Xunit.Abstractions;

namespace SDEngine.Editor.Tests;

public class HierarchyViewModelTests(ITestOutputHelper output)
{
    // 1
    [Fact]
    public void RowsFollowTheChildOrderAndDepth()
    {
        var (document, ids) = TestScenes.Tree("Root(A(A1,A2),B)");
        var hierarchy = new HierarchyViewModel(document, new SelectionService());
        hierarchy.ExpandAll();
        Assert.Equal(["Root", "A", "A1", "A2", "B"], hierarchy.VisibleRows.Skip(1).Select(row => row.Name));  // 先頭はシーンの行
        Assert.Equal([0, 1, 2, 2, 1], hierarchy.VisibleRows.Skip(1).Select(row => row.Depth));
        Assert.Equal([true, true, false, false, false], hierarchy.VisibleRows.Skip(1).Select(row => row.HasChildren));
    }

    // 2
    [Fact]
    public void CollapsingHidesTheDescendants()
    {
        var (document, ids) = TestScenes.Tree("Root(A(A1,A2),B)");
        var hierarchy = new HierarchyViewModel(document, new SelectionService());
        hierarchy.ExpandAll();
        var a = hierarchy.VisibleRows.Single(row => row.Id == ids["A"]);

        a.IsExpanded = false;

        Assert.Equal(["Root", "A", "B"], hierarchy.VisibleRows.Skip(1).Select(row => row.Name));
        a.IsExpanded = true;
        Assert.Equal(["Root", "A", "A1", "A2", "B"], hierarchy.VisibleRows.Skip(1).Select(row => row.Name));
    }

    [Fact]
    public void ExpandingASubtreeOpensAllItsDescendantsOnly()
    {
        var (document, ids) = TestScenes.Tree("Root(A(A1(A11)),B(B1))");
        var hierarchy = new HierarchyViewModel(document, new SelectionService());

        hierarchy.SetExpanded(ids["A"], true);

        Assert.Equal(["Root", "A", "A1", "A11", "B"], hierarchy.VisibleRows.Skip(1).Select(row => row.Name));
        hierarchy.SetExpanded(ids["A"], false);
        Assert.Equal(["Root", "A", "B"], hierarchy.VisibleRows.Skip(1).Select(row => row.Name));
        hierarchy.CollapseAll();
        Assert.Equal(["Root"], hierarchy.VisibleRows.Skip(1).Select(row => row.Name));
    }

    [Fact]
    public void OnlyTheRootsAreExpandedAtFirst()
    {
        var (document, _) = TestScenes.Tree("Root(A(A1),B)");
        var hierarchy = new HierarchyViewModel(document, new SelectionService());

        Assert.Equal(["Root", "A", "B"], hierarchy.VisibleRows.Skip(1).Select(row => row.Name));
    }

    // 3
    [Fact]
    public void CtrlClickAddsToTheSelection()
    {
        var (document, ids) = TestScenes.Tree("Root(A,B)");
        var selection = new SelectionService();
        var hierarchy = new HierarchyViewModel(document, selection);
        hierarchy.Click(ids["A"], ClickModifiers.None);
        hierarchy.Click(ids["B"], ClickModifiers.Ctrl);
        Assert.Equal([ids["A"], ids["B"]], selection.Selected);
        Assert.Equal(ids["B"], selection.Primary);
        Assert.Equal([ids["A"], ids["B"]], hierarchy.VisibleRows.Where(row => row.IsSelected).Select(row => row.Id));
    }

    [Fact]
    public void CtrlClickOnASelectedRowRemovesItAndKeepsAPrimary()
    {
        var (document, ids) = TestScenes.Tree("Root(A,B,C)");
        var selection = new SelectionService();
        var hierarchy = new HierarchyViewModel(document, selection);
        hierarchy.Click(ids["A"], ClickModifiers.None);
        hierarchy.Click(ids["B"], ClickModifiers.Ctrl);

        hierarchy.Click(ids["B"], ClickModifiers.Ctrl);

        Assert.Equal([ids["A"]], selection.Selected);
        Assert.Equal(ids["A"], selection.Primary);
        hierarchy.Click(ids["A"], ClickModifiers.Ctrl);
        Assert.Empty(selection.Selected);
        Assert.Null(selection.Primary);
    }

    [Fact]
    public void PlainClickReplacesTheSelection()
    {
        var (document, ids) = TestScenes.Tree("Root(A,B)");
        var selection = new SelectionService();
        var hierarchy = new HierarchyViewModel(document, selection);
        hierarchy.Click(ids["A"], ClickModifiers.None);
        hierarchy.Click(ids["B"], ClickModifiers.Ctrl);

        hierarchy.Click(ids["A"], ClickModifiers.None);

        Assert.Equal([ids["A"]], selection.Selected);
        Assert.False(hierarchy.VisibleRows.Single(row => row.Id == ids["B"]).IsSelected);
    }

    [Fact]
    public void SelectionChangedElsewhereIsShownOnTheRows()
    {
        var (document, ids) = TestScenes.Tree("Root(A,B)");
        var selection = new SelectionService();
        var hierarchy = new HierarchyViewModel(document, selection);

        selection.Set([ids["B"]], ids["B"]);

        Assert.Equal([ids["B"]], hierarchy.VisibleRows.Where(row => row.IsSelected).Select(row => row.Id));
    }

    // 4
    [Fact]
    public void NewEntityAppearsWithoutRebuildingAllRows()
    {
        var (document, ids) = TestScenes.Tree("Root(A,B)");
        var hierarchy = new HierarchyViewModel(document, new SelectionService());
        var before = hierarchy.VisibleRows.ToList();

        var added = TestScenes.AddChild(document, ids["Root"], "C");

        Assert.Equal(before.Count + 1, hierarchy.VisibleRows.Count);
        Assert.All(before, row => Assert.Same(row, hierarchy.VisibleRows.Single(other => other.Id == row.Id && other.IsSceneRow == row.IsSceneRow)));
        Assert.Equal(added, hierarchy.VisibleRows[^1].Id);
        Assert.Equal("C", hierarchy.VisibleRows[^1].Name);
    }

    [Fact]
    public void DestroyedEntityAndItsDescendantsDisappear()
    {
        var (document, ids) = TestScenes.Tree("Root(A(A1),B)");
        var hierarchy = new HierarchyViewModel(document, new SelectionService());
        hierarchy.ExpandAll();

        document.DestroyEntity(ids["A"]);

        Assert.Equal(["Root", "B"], hierarchy.VisibleRows.Skip(1).Select(row => row.Name));
    }

    [Fact]
    public void ReparentMovesTheRowAndChangesTheDepth()
    {
        var (document, ids) = TestScenes.Tree("Root(A,B(B1))");
        var hierarchy = new HierarchyViewModel(document, new SelectionService());
        hierarchy.ExpandAll();
        var rowOfA = hierarchy.VisibleRows.Single(row => row.Id == ids["A"]);

        document.Reparent(ids["A"], ids["B1"], 0);

        Assert.Equal(["Root", "B", "B1", "A"], hierarchy.VisibleRows.Skip(1).Select(row => row.Name));
        Assert.Same(rowOfA, hierarchy.VisibleRows[^1]);
        Assert.Equal(3, rowOfA.Depth);
        Assert.True(hierarchy.VisibleRows.Single(row => row.Id == ids["B1"]).HasChildren);
    }

    [Fact]
    public void RenameUpdatesTheRowName()
    {
        var (document, ids) = TestScenes.Tree("Root(A)");
        var hierarchy = new HierarchyViewModel(document, new SelectionService());

        TestScenes.Rename(document, ids["A"], "Renamed");

        Assert.Equal("Renamed", hierarchy.VisibleRows.Single(row => row.Id == ids["A"]).Name);
    }

    [Fact]
    public void ReplacingTheDocumentRebuildsTheRows()
    {
        var (document, _) = TestScenes.Tree("Root(A)");
        var hierarchy = new HierarchyViewModel(document, new SelectionService());
        var other = TestScenes.Load(TestPaths.LargeHierarchy);

        document.ReplaceAll(other.Entities().Select(entity => entity));

        Assert.Equal("Sponza", hierarchy.VisibleRows[1].Name);
        Assert.True(hierarchy.VisibleRows.Count > 2);
    }

    // 6
    [Fact]
    public void ShiftClickSelectsTheVisibleRangeFromTheAnchor()
    {
        var (document, ids) = TestScenes.Tree("Root(A,B,C,D)");
        var selection = new SelectionService();
        var hierarchy = new HierarchyViewModel(document, selection);
        hierarchy.ExpandAll();
        hierarchy.Click(ids["B"], ClickModifiers.None);
        hierarchy.Click(ids["D"], ClickModifiers.Shift);
        Assert.Equal([ids["B"], ids["C"], ids["D"]], selection.Selected);
    }

    [Fact]
    public void ShiftClickSkipsTheRowsThatAreHidden()
    {
        var (document, ids) = TestScenes.Tree("Root(A(A1),B,C)");
        var selection = new SelectionService();
        var hierarchy = new HierarchyViewModel(document, selection);  // A は閉じている
        hierarchy.Click(ids["A"], ClickModifiers.None);
        hierarchy.Click(ids["C"], ClickModifiers.Shift);
        Assert.Equal([ids["A"], ids["B"], ids["C"]], selection.Selected);
    }

    [Fact]
    public void ShiftClickKeepsTheAnchorAndGoesUpwardToo()
    {
        var (document, ids) = TestScenes.Tree("Root(A,B,C,D)");
        var selection = new SelectionService();
        var hierarchy = new HierarchyViewModel(document, selection);
        hierarchy.Click(ids["C"], ClickModifiers.None);
        hierarchy.Click(ids["A"], ClickModifiers.Shift);
        Assert.Equal([ids["A"], ids["B"], ids["C"]], selection.Selected);
        hierarchy.Click(ids["D"], ClickModifiers.Shift);
        Assert.Equal([ids["C"], ids["D"]], selection.Selected);
    }

    [Fact]
    public void ShiftClickWithoutAnAnchorSelectsOnlyThatRow()
    {
        var (document, ids) = TestScenes.Tree("Root(A,B)");
        var selection = new SelectionService();
        var hierarchy = new HierarchyViewModel(document, selection);
        hierarchy.Click(ids["B"], ClickModifiers.Shift);
        Assert.Equal([ids["B"]], selection.Selected);
    }

    [Fact]
    public void CtrlShiftClickAddsTheRangeToTheSelection()
    {
        var (document, ids) = TestScenes.Tree("Root(A,B,C,D,E)");
        var selection = new SelectionService();
        var hierarchy = new HierarchyViewModel(document, selection);
        hierarchy.Click(ids["A"], ClickModifiers.None);
        hierarchy.Click(ids["C"], ClickModifiers.Ctrl);
        hierarchy.Click(ids["E"], ClickModifiers.Ctrl | ClickModifiers.Shift);
        Assert.Equal([ids["A"], ids["C"], ids["D"], ids["E"]], selection.Selected);
    }

    [Fact]
    public void SceneRowShowsTheSceneNameAndTheUnsavedMark()
    {
        var (document, ids) = TestScenes.Tree("Root(A)");
        document.MarkSaved();
        var hierarchy = new HierarchyViewModel(document, new SelectionService());
        var sceneRow = hierarchy.VisibleRows[0];
        Assert.True(sceneRow.IsSceneRow);
        Assert.Equal("Untitled", sceneRow.Name);

        TestScenes.Rename(document, ids["A"], "A2");
        Assert.Equal("Untitled*", sceneRow.Name);

        document.FilePath = @"C:\Scenes\Level1.scene";
        Assert.Equal("Level1*", sceneRow.Name);

        document.MarkSaved();   // 保存
        Assert.Equal("Level1", sceneRow.Name);
        Assert.Same(sceneRow, hierarchy.VisibleRows[0]);
    }

    // 種類のアイコン: 主なコンポーネントで決まり、コンポーネントを足したり外したりすると変わる。
    [Fact]
    public void RowIconFollowsTheMainComponent()
    {
        var (document, ids) = TestScenes.Tree("Root(A,B)");
        document.AddComponent(ids["A"], new ComponentData("MeshFilter"));
        document.AddComponent(ids["A"], new ComponentData("MeshRenderer"));
        document.AddComponent(ids["B"], new ComponentData("Light"));
        var hierarchy = new HierarchyViewModel(document, new SelectionService());
        HierarchyRowViewModel Row(string name) => hierarchy.VisibleRows.Single(row => !row.IsSceneRow && row.Id == ids[name]);

        Assert.Equal(HierarchyRowViewModel.SceneIconKey, hierarchy.VisibleRows[0].IconKey);
        Assert.Equal(HierarchyRowViewModel.EntityIconKey, Row("Root").IconKey);
        Assert.Equal("MeshRenderer", Row("A").IconKey);
        Assert.Equal("Light", Row("B").IconKey);

        document.AddComponent(ids["A"], new ComponentData("Camera"));   // Camera は Mesh Renderer より先
        Assert.Equal("Camera", Row("A").IconKey);
        document.RemoveComponent(ids["A"], "Camera");
        Assert.Equal("MeshRenderer", Row("A").IconKey);
    }

    [Fact]
    public void ClickingTheSceneRowClearsTheSelection()
    {
        var (document, ids) = TestScenes.Tree("Root(A)");
        var selection = new SelectionService();
        var hierarchy = new HierarchyViewModel(document, selection);
        hierarchy.Click(ids["A"], ClickModifiers.None);

        hierarchy.ClearSelection();

        Assert.Empty(selection.Selected);
    }

    [Fact]
    public void ArrowNavigationMovesTheSelectionAndExpands()
    {
        var (document, ids) = TestScenes.Tree("Root(A(A1),B)");
        var selection = new SelectionService();
        var hierarchy = new HierarchyViewModel(document, selection);

        hierarchy.MoveSelection(1, extend: false);
        Assert.Equal([ids["Root"]], selection.Selected);
        hierarchy.MoveSelection(1, extend: false);
        Assert.Equal([ids["A"]], selection.Selected);
        hierarchy.ExpandOrEnter();   // 右矢印: 閉じていれば開く
        Assert.Equal(["Root", "A", "A1", "B"], hierarchy.VisibleRows.Skip(1).Select(row => row.Name));
        hierarchy.ExpandOrEnter();   // 開いていれば最初の子へ
        Assert.Equal([ids["A1"]], selection.Selected);
        hierarchy.CollapseOrLeave(); // 左矢印: 子なしなら親へ
        Assert.Equal([ids["A"]], selection.Selected);
        hierarchy.CollapseOrLeave(); // 開いていれば閉じる
        Assert.Equal(["Root", "A", "B"], hierarchy.VisibleRows.Skip(1).Select(row => row.Name));
        hierarchy.MoveSelection(5, extend: true);
        Assert.Equal([ids["A"], ids["B"]], selection.Selected);
    }

    // 5. 時間（Measure は 1 回目を捨て、続く 5 回の最大値）
    [Fact]
    public void LargeHierarchyIsBuiltSelectedAndExpandedInTime()
    {
        var document = TestScenes.Load(TestPaths.LargeHierarchy);
        var build = Measure.Milliseconds(() => new HierarchyViewModel(document, new SelectionService()));
        var hierarchy = new HierarchyViewModel(document, new SelectionService());
        var last = document.LastEntity();
        var selection = new SelectionService();
        hierarchy = new HierarchyViewModel(document, selection);
        var selectionChanges = 0;
        selection.Changed += (_, _) => selectionChanges++;
        // 測る処理の中で、毎回、選択を空にしてから選ぶ（同じ選択への Set は何もせずに戻るため）
        var select = Measure.Milliseconds(() => { hierarchy.ClearSelection(); hierarchy.Click(last, ClickModifiers.None); });
        Assert.Equal(11, selectionChanges);   // 6 回（捨てる 1 回 + 測る 5 回）× 2（空にする、選ぶ）から、最初の「空にする」（もとから空）を除く。毎回、実際に選択が変わった
        Assert.Equal([last], selection.Selected);

        hierarchy.ExpandAll();
        var fullRows = hierarchy.VisibleRows.Count;
        var expandedCounts = new List<int>();
        var collapsedCounts = new List<int>();
        var expand = Measure.Milliseconds(() =>
        {
            hierarchy.CollapseAll();
            collapsedCounts.Add(hierarchy.VisibleRows.Count);
            hierarchy.ExpandAll();
            expandedCounts.Add(hierarchy.VisibleRows.Count);
        });
        Assert.All(collapsedCounts, count => Assert.True(count < fullRows, $"閉じても行が減らない: {count}/{fullRows}"));
        Assert.All(expandedCounts, count => Assert.Equal(fullRows, count));

        var matchedCounts = new List<int>();
        var search = Measure.Milliseconds(() =>   // 最小の検索。毎回、空から始まり、空に戻る
        {
            hierarchy.SearchText = "Spine";
            matchedCounts.Add(hierarchy.VisibleRows.Count);
            hierarchy.SearchText = "";
        });
        Assert.All(matchedCounts, count => Assert.True(count > 0 && count < fullRows, $"検索の結果が不正: {count}/{fullRows}"));
        Assert.Equal(fullRows, hierarchy.VisibleRows.Count);

        output.WriteLine($"rows {document.EntityCount} (visible when all open {fullRows}): build {build:F2} ms, select {select:F2} ms, expand {expand:F2} ms, search {search:F2} ms");
        Assert.True(document.EntityCount >= 200, $"数百の行にならない: {document.EntityCount}");
        Assert.True(build <= 500, $"build {build} ms");
        Assert.True(select <= 100, $"select {select} ms");
        Assert.True(expand <= 100, $"expand {expand} ms");
        Assert.True(search <= 100, $"search {search} ms");
    }

    // 8（最小の検索）
    [Fact]
    public void SearchShowsOnlyTheEntitiesWhoseNameContainsTheText()
    {
        var (document, ids) = TestScenes.Tree("Root(Main Camera, Sun, Environment(Lamp))");
        var hierarchy = new HierarchyViewModel(document, new SelectionService()) { SearchText = "am" };
        Assert.Equal([ids["Main Camera"], ids["Lamp"]], hierarchy.VisibleRows.Select(row => row.Id));
        Assert.All(hierarchy.VisibleRows, row => Assert.Equal(0, row.Depth));   // 字下げなしの平らな一覧
        hierarchy.SearchText = "";
        Assert.Contains(hierarchy.VisibleRows, row => row.Id == ids["Environment"]);   // ツリーに戻る
        Assert.Equal(1, hierarchy.VisibleRows.Single(row => row.Id == ids["Environment"]).Depth);
    }

    [Fact]
    public void SearchIgnoresCaseAndFollowsRenames()
    {
        var (document, ids) = TestScenes.Tree("Root(Alpha,Beta)");
        var hierarchy = new HierarchyViewModel(document, new SelectionService()) { SearchText = "ALPHA" };
        Assert.Equal([ids["Alpha"]], hierarchy.VisibleRows.Select(row => row.Id));

        TestScenes.Rename(document, ids["Beta"], "alphabet");

        Assert.Equal([ids["Alpha"], ids["Beta"]], hierarchy.VisibleRows.Select(row => row.Id));
    }

    [Theory]
    [InlineData("Main Camera", "cam", true)]
    [InlineData("Main Camera", "CAMERA", true)]
    [InlineData("Main Camera", "x", false)]
    [InlineData("Main Camera", "", true)]
    public void SearchQueryMatchesPartOfTheNameIgnoringCase(string name, string text, bool expected)
    {
        var (document, ids) = TestScenes.Tree(name);
        Assert.Equal(expected, new HierarchySearchQuery(text).Matches(document.Find(ids[name])!));
        Assert.Equal(text.Length == 0, new HierarchySearchQuery(text).IsEmpty);
    }
}
