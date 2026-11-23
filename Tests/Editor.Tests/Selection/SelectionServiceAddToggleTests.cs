using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Selection;
using Xunit;

namespace SDEngine.Editor.Tests;

// FR-EDT-10: SelectionService の Add / Toggle / Clear と主の決まり。
public class SelectionServiceAddToggleTests
{
    private static readonly EntityId A = EntityId.Parse("000000000000000000000000000000a1");
    private static readonly EntityId B = EntityId.Parse("000000000000000000000000000000b2");
    private static readonly EntityId C = EntityId.Parse("000000000000000000000000000000c3");

    [Fact]
    public void Add_keeps_the_previous_selection_and_makes_the_new_one_primary()
    {
        var selection = new SelectionService();
        selection.Set([A], A);
        var count = 0;
        selection.Changed += (_, _) => ++count;

        selection.Add(B);

        Assert.Equal([A, B], selection.Selected);
        Assert.Equal(B, selection.Primary);
        Assert.Equal(1, count);
    }

    [Fact]
    public void Add_of_an_already_selected_id_only_moves_the_primary()
    {
        var selection = new SelectionService();
        selection.Set([A, B], B);

        selection.Add(A);

        Assert.Equal([A, B], selection.Selected);
        Assert.Equal(A, selection.Primary);
    }

    [Fact]
    public void Add_of_the_same_primary_raises_nothing()
    {
        var selection = new SelectionService();
        selection.Set([A, B], B);
        var count = 0;
        selection.Changed += (_, _) => ++count;

        selection.Add(B);

        Assert.Equal(0, count);
    }

    [Fact]
    public void Toggle_of_an_unselected_id_adds_it_as_primary()
    {
        var selection = new SelectionService();
        selection.Set([A], A);

        selection.Toggle(B);

        Assert.Equal([A, B], selection.Selected);
        Assert.Equal(B, selection.Primary);
    }

    [Fact]
    public void Toggle_of_the_primary_moves_primary_to_the_last_remaining()
    {
        var selection = new SelectionService();
        selection.Set([A, B, C], C);

        selection.Toggle(C);

        Assert.Equal([A, B], selection.Selected);
        Assert.Equal(B, selection.Primary);
    }

    [Fact]
    public void Toggle_of_a_non_primary_keeps_the_primary()
    {
        var selection = new SelectionService();
        selection.Set([A, B, C], C);

        selection.Toggle(A);

        Assert.Equal([B, C], selection.Selected);
        Assert.Equal(C, selection.Primary);
    }

    [Fact]
    public void Toggle_of_the_only_selected_empties_the_selection()
    {
        var selection = new SelectionService();
        selection.Set([A], A);

        selection.Toggle(A);

        Assert.Empty(selection.Selected);
        Assert.Null(selection.Primary);
    }

    [Fact]
    public void Clear_empties_once_and_does_nothing_when_already_empty()
    {
        var selection = new SelectionService();
        selection.Set([A, B], B);
        var count = 0;
        selection.Changed += (_, _) => ++count;

        selection.Clear();
        selection.Clear();

        Assert.Empty(selection.Selected);
        Assert.Null(selection.Primary);
        Assert.Equal(1, count);
    }
}