using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests;

/// <summary>FR-HIE-05: 無効のエンティティの行を灰色にする（行の <c>IsActive</c>）。</summary>
public sealed class InactiveRowTests
{
    [Fact]
    public void InactiveEntityRowIsMarkedInactive()  // 1
    {
        var (document, ids) = TestScenes.Tree("Root(A,B)");
        document.EntityInfo(ids["A"]).IsActive = false;
        var hierarchy = new HierarchyViewModel(document, new SelectionService());
        Assert.False(hierarchy.FindRow(ids["A"])!.IsActive);
        Assert.True(hierarchy.FindRow(ids["B"])!.IsActive);
    }

    [Fact]
    public void ChangingActiveUpdatesTheExistingRow()  // 2
    {
        var (document, ids) = TestScenes.Tree("Root(A)");
        var hierarchy = new HierarchyViewModel(document, new SelectionService());
        var row = hierarchy.FindRow(ids["A"])!;
        var stack = new UndoStack();
        stack.Execute(SetFieldsCommand.Create(document, ids["A"], "EntityInfo", ("isActive", System.Text.Json.Nodes.JsonValue.Create(false))));
        Assert.False(row.IsActive);
        stack.Undo();
        Assert.True(row.IsActive);
        stack.Redo();
        Assert.False(row.IsActive);
    }

    [Fact]
    public void InactiveRowCanStillBeSelected()  // 3
    {
        var (document, ids) = TestScenes.Tree("Root(A)");
        document.EntityInfo(ids["A"]).IsActive = false;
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
        stack.Execute(SetFieldsCommand.Create(document, ids["A"], "EntityInfo", ("isActive", System.Text.Json.Nodes.JsonValue.Create(false))));
        Assert.False(hierarchy.FindRow(ids["A1"])!.IsActive);
        Assert.False(hierarchy.FindRow(ids["A2"])!.IsActive);
        Assert.True(hierarchy.FindRow(ids["Root"])!.IsActive);
        stack.Undo();
        Assert.True(hierarchy.FindRow(ids["A2"])!.IsActive);
    }

    [Fact]
    public void MovingUnderAnInactiveParentMakesTheRowInactive()  // 5
    {
        var (document, ids) = TestScenes.Tree("Root(A(A1),B)");
        document.EntityInfo(ids["B"]).IsActive = false;
        var stack = new UndoStack();
        var hierarchy = new HierarchyViewModel(document, new SelectionService(), stack);
        Assert.True(hierarchy.FindRow(ids["A1"])!.IsActive);
        hierarchy.Drop!.Drop([ids["A"]], ids["B"], DropPosition.Inside);
        Assert.False(hierarchy.FindRow(ids["A"])!.IsActive);
        Assert.False(hierarchy.FindRow(ids["A1"])!.IsActive);
        stack.Undo();
        Assert.True(hierarchy.FindRow(ids["A"])!.IsActive);
        Assert.True(hierarchy.FindRow(ids["A1"])!.IsActive);
    }

    [Fact]
    public void ReplacingTheDocumentRecomputesActive()
    {
        var (document, ids) = TestScenes.Tree("Root(A(A1))");
        document.EntityInfo(ids["A"]).IsActive = false;
        var hierarchy = new HierarchyViewModel(document, new SelectionService());
        Assert.False(hierarchy.FindRow(ids["A1"])!.IsActive);
        var (other, otherIds) = TestScenes.Tree("Root(A(A1))");
        document.ReplaceAll(other.Entities().ToList());
        var replacedChild = hierarchy.FindRow(otherIds["A1"]);
        Assert.NotNull(replacedChild);
        Assert.True(replacedChild!.IsActive);
        Assert.All(hierarchy.VisibleRows.Where(row => !row.IsSceneRow), row => Assert.True(row.IsActive));
    }

    [Fact]
    public void ChangingNameAndActiveInOneCommandUpdatesBoth()
    {
        var (document, ids) = TestScenes.Tree("Root(A)");
        var hierarchy = new HierarchyViewModel(document, new SelectionService());
        var row = hierarchy.FindRow(ids["A"])!;
        hierarchy.SearchText = "Zed";
        Assert.DoesNotContain(hierarchy.VisibleRows, r => r.Id == ids["A"]);
        new UndoStack().Execute(SetFieldsCommand.Create(document, ids["A"], "EntityInfo",
            ("isActive", System.Text.Json.Nodes.JsonValue.Create(false)),
            ("name", System.Text.Json.Nodes.JsonValue.Create("Zed"))));
        Assert.False(row.IsActive);
        Assert.Equal("Zed", row.Name);
        Assert.Contains(hierarchy.VisibleRows, r => r.Id == ids["A"]);
    }
}
