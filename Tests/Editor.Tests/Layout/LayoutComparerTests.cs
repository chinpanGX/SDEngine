using SDEngine.Editor.Core.Layout;
using Xunit;

namespace SDEngine.Editor.Tests.Layout;

public class LayoutComparerTests
{
    private static LayoutSummary Make(params PanelPlacement[] panels) => new(panels);

    [Fact]
    public void SameLayoutHasNoDifferences()
    {
        var a = Make(new PanelPlacement("A", DockRegion.Left, 0.25, 1), new PanelPlacement("B", DockRegion.Right, 0.75, 1));

        Assert.Empty(LayoutComparer.Compare(a, a, 0.05));
    }

    [Fact]
    public void RatioWithinTheToleranceIsAccepted()
    {
        var expected = Make(new PanelPlacement("A", DockRegion.Left, 0.25, 1));
        var actual = Make(new PanelPlacement("A", DockRegion.Left, 0.29, 1));

        Assert.Empty(LayoutComparer.Compare(expected, actual, 0.05));
    }

    [Fact]
    public void RatioOutsideTheToleranceIsReported()
    {
        var expected = Make(new PanelPlacement("A", DockRegion.Left, 0.25, 1));
        var actual = Make(new PanelPlacement("A", DockRegion.Left, 0.31, 1));

        var differences = LayoutComparer.Compare(expected, actual, 0.05);

        var difference = Assert.Single(differences);
        Assert.Contains("A", difference);
    }

    [Fact]
    public void RegionMismatchIsReported()
    {
        var expected = Make(new PanelPlacement("A", DockRegion.Left, 0.25, 1));
        var actual = Make(new PanelPlacement("A", DockRegion.Right, 0.25, 1));

        Assert.NotEmpty(LayoutComparer.Compare(expected, actual, 0.05));
    }

    [Fact]
    public void TabOrderMismatchIsReported()
    {
        var expected = Make(new PanelPlacement("A", DockRegion.Center, 1, 1), new PanelPlacement("B", DockRegion.Center, 1, 1));
        var actual = Make(new PanelPlacement("B", DockRegion.Center, 1, 1), new PanelPlacement("A", DockRegion.Center, 1, 1));

        Assert.NotEmpty(LayoutComparer.Compare(expected, actual, 0.05));
    }

    [Fact]
    public void MissingAndExtraPanelsAreReported()
    {
        var expected = Make(new PanelPlacement("A", DockRegion.Left, 1, 1));
        var actual = Make(new PanelPlacement("B", DockRegion.Left, 1, 1));

        var differences = LayoutComparer.Compare(expected, actual, 0.05);

        Assert.Contains(differences, d => d.Contains("A"));
        Assert.Contains(differences, d => d.Contains("B"));
    }

    [Fact]
    public void UnknownExpectedRatioIsNotCompared()
    {
        var expected = Make(new PanelPlacement("A", DockRegion.Floating, double.NaN, double.NaN));
        var known = Make(new PanelPlacement("A", DockRegion.Floating, 0.5, 0.5));

        Assert.Empty(LayoutComparer.Compare(expected, known, 0.05));
    }

    [Fact]
    public void UnknownActualRatioAgainstAKnownExpectedIsReported()
    {
        var expected = Make(new PanelPlacement("A", DockRegion.Left, 0.5, 1));
        var unknown = Make(new PanelPlacement("A", DockRegion.Left, double.NaN, 1));

        Assert.NotEmpty(LayoutComparer.Compare(expected, unknown, 0.05));
    }
}
