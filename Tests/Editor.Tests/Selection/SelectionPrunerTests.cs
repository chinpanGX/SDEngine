using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Selection;
using Xunit;

namespace SDEngine.Editor.Tests;

// FR-EDT-10: シーンから消えたエンティティを選択から外す。
public class SelectionPrunerTests
{
    [Fact]
    public void Deleted_entity_leaves_the_selection_and_primary_falls_back_to_the_last_remaining()
    {
        var (document, ids) = TestScenes.Tree("A,B,C");
        var selection = new SelectionService();
        using var pruner = new SelectionPruner(document, selection);
        selection.Set([ids["A"], ids["B"], ids["C"]], ids["C"]);

        document.DestroyEntity(ids["C"]);

        Assert.Equal([ids["A"], ids["B"]], selection.Selected);
        Assert.Equal(ids["B"], selection.Primary);
    }

    [Fact]
    public void Deleting_a_parent_removes_the_selected_descendants_too()
    {
        var (document, ids) = TestScenes.Tree("P(Q),R");
        var selection = new SelectionService();
        using var pruner = new SelectionPruner(document, selection);
        selection.Set([ids["Q"], ids["R"]], ids["Q"]);

        document.DestroyEntity(ids["P"]);

        Assert.Equal([ids["R"]], selection.Selected);
        Assert.Equal(ids["R"], selection.Primary);
    }

    [Fact]
    public void Deleting_an_unselected_entity_raises_nothing()
    {
        var (document, ids) = TestScenes.Tree("A,B");
        var selection = new SelectionService();
        using var pruner = new SelectionPruner(document, selection);
        selection.Set([ids["A"]], ids["A"]);
        var count = 0;
        selection.Changed += (_, _) => ++count;

        document.DestroyEntity(ids["B"]);

        Assert.Equal(0, count);
        Assert.Equal([ids["A"]], selection.Selected);
    }

    [Fact]
    public void ReplaceAll_drops_the_entities_that_are_gone_and_keeps_the_ones_that_remain()
    {
        var (document, ids) = TestScenes.Tree("A,B");
        var selection = new SelectionService();
        using var pruner = new SelectionPruner(document, selection);
        selection.Set([ids["A"], ids["B"]], ids["B"]);
        var kept = document.Find(ids["A"])!;

        document.ReplaceAll([kept]);

        Assert.Equal([ids["A"]], selection.Selected);
        Assert.Equal(ids["A"], selection.Primary);
    }

    [Fact]
    public void After_Dispose_it_no_longer_prunes()
    {
        var (document, ids) = TestScenes.Tree("A");
        var selection = new SelectionService();
        var pruner = new SelectionPruner(document, selection);
        selection.Set([ids["A"]], ids["A"]);
        pruner.Dispose();

        document.DestroyEntity(ids["A"]);

        Assert.Equal([ids["A"]], selection.Selected);
    }
}