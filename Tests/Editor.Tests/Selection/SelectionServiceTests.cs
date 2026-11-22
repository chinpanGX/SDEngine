using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Selection;
using Xunit;

namespace SDEngine.Editor.Tests;

// FR-INS-01 が先に作る最小の SelectionService（FR-EDT-10 の SelectionServiceTests の 1 と 2）。
public class SelectionServiceTests
{
    private static readonly EntityId A = EntityId.Parse("000000000000000000000000000000a1");
    private static readonly EntityId B = EntityId.Parse("000000000000000000000000000000b2");

    [Fact]
    public void Set_replaces_the_selection_and_raises_Changed_once()
    {
        var selection = new SelectionService();
        var count = 0;
        selection.Changed += (_, _) => ++count;

        selection.Set([A], A);
        selection.Set([B, A], B);

        Assert.Equal([B, A], selection.Selected);
        Assert.Equal(B, selection.Primary);
        Assert.Equal(2, count);
    }

    [Fact]
    public void Set_with_the_same_content_does_not_raise_Changed()
    {
        var selection = new SelectionService();
        selection.Set([A, B], A);
        var count = 0;
        selection.Changed += (_, _) => ++count;

        selection.Set([A, B], A);

        Assert.Equal(0, count);
    }

    [Fact]
    public void Changing_only_the_primary_raises_Changed()
    {
        var selection = new SelectionService();
        selection.Set([A, B], A);
        var count = 0;
        selection.Changed += (_, _) => ++count;

        selection.Set([A, B], B);

        Assert.Equal(1, count);
        Assert.Equal(B, selection.Primary);
    }

    [Fact]
    public void Empty_selection_has_no_primary()
    {
        var selection = new SelectionService();

        Assert.Empty(selection.Selected);
        Assert.Null(selection.Primary);
    }

    [Fact]
    public void Primary_must_be_one_of_the_selected()
    {
        var selection = new SelectionService();

        Assert.Throws<ArgumentException>(() => selection.Set([A], B));
        Assert.Throws<ArgumentException>(() => selection.Set([], A));
    }

    [Fact]
    public void Duplicate_ids_are_dropped_keeping_the_first_position()
    {
        var selection = new SelectionService();

        selection.Set([A, B, A], null);

        Assert.Equal([A, B], selection.Selected);
        Assert.Null(selection.Primary);
    }
}