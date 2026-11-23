using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests;

// FR-EDT-10: Hierarchy、Scene View（クリック選択）、Inspector が同じ SelectionService を見る。
public class SharedSelectionTests
{
    [Fact]
    public void HierarchySceneViewAndInspectorSeeTheSameSelection()
    {
        var (document, ids) = TestScenes.Tree("A,B,C");
        var selection = new SelectionService();
        using var hierarchy = new HierarchyViewModel(document, selection);
        var picks = new ScenePickHandler(selection, connected: () => true);
        using var inspector = new InspectorViewModel(document, selection, new UndoStack(), SampleScenes.LoadSchema());

        hierarchy.Click(ids["B"], ClickModifiers.None);
        Assert.Equal(ids["B"], inspector.TargetId);

        picks.OnPicked(new Picked { Guid = JsonValue.Create(ids["C"].ToString()), Ctrl = false, Shift = false });

        Assert.True(hierarchy.FindRow(ids["C"])!.IsSelected);
        Assert.False(hierarchy.FindRow(ids["B"])!.IsSelected);
        Assert.Equal(ids["C"], inspector.TargetId);
    }

    [Fact]
    public void Deleting_the_selected_entity_clears_all_three_views_with_the_pruner()
    {
        var (document, ids) = TestScenes.Tree("A,B");
        var selection = new SelectionService();
        using var pruner = new SelectionPruner(document, selection);
        using var hierarchy = new HierarchyViewModel(document, selection);
        using var inspector = new InspectorViewModel(document, selection, new UndoStack(), SampleScenes.LoadSchema());
        hierarchy.Click(ids["B"], ClickModifiers.None);

        document.DestroyEntity(ids["B"]);

        Assert.Empty(selection.Selected);
        Assert.Null(inspector.TargetId);
    }

    [Fact]
    public void Selection_is_not_pushed_to_the_undo_stack()
    {
        var (document, ids) = TestScenes.Tree("A,B");
        var selection = new SelectionService();
        var undo = new UndoStack();
        using var hierarchy = new HierarchyViewModel(document, selection, undo);

        hierarchy.Click(ids["A"], ClickModifiers.None);
        hierarchy.Click(ids["B"], ClickModifiers.Ctrl);

        Assert.False(undo.CanUndo);
    }
}