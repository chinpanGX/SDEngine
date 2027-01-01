using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector.Animator;
using Xunit;

namespace SDEngine.Editor.Tests.Inspector;

public sealed class BlendTreeDiagramTests
{
    [Fact]
    public void Triangles_ReachTheNeighbors()
    {
        var three = BlendTreeDiagram.Triangles([0, 1, 3]);
        Assert.Equal([0, 1 / 3f, 1], three.Select(line => line[1].X));
        Assert.Equal([new GraphPosition(0, 0), new GraphPosition(0, 0), new GraphPosition(1 / 3f, 1)], three[0]);
        Assert.Equal([new GraphPosition(0, 1), new GraphPosition(1 / 3f, 0), new GraphPosition(1, 1)], three[1]);
        Assert.Equal([new GraphPosition(1 / 3f, 1), new GraphPosition(1, 0), new GraphPosition(1, 0)], three[2]);

        Assert.Equal([0.5f, 0.5f], BlendTreeDiagram.Triangles([1, 1]).Select(line => line[1].X));
        Assert.Equal([0, 0.5f, 0.5f, 1], BlendTreeDiagram.Triangles([0, 1, 1, 2]).Select(line => line[1].X));
        // 小さい順でない並びは、子の順に戻す。
        Assert.Equal([1, 0, 1 / 3f], BlendTreeDiagram.Triangles([3, 0, 1]).Select(line => line[1].X));
        Assert.All(
            BlendTreeDiagram.Triangles([float.NaN, float.MinValue, float.MaxValue, float.PositiveInfinity]).SelectMany(line => line),
            point => Assert.True(float.IsFinite(point.X) && float.IsFinite(point.Y)));
        Assert.Empty(BlendTreeDiagram.Triangles([]));
    }

    [Fact]
    public void Points_KeepTheAspect()
    {
        Assert.Equal(
            [new GraphPosition(0.95f, 0.5f), new GraphPosition(0.5f, 0.275f), new GraphPosition(0.5f, 0.5f)],
            BlendTreeDiagram.Points([new GraphPosition(2, 0), new GraphPosition(0, 1), default]));
        Assert.Equal([new GraphPosition(0.5f, 0.5f), new GraphPosition(0.5f, 0.5f)], BlendTreeDiagram.Points([default, default]));
        Assert.Equal([new GraphPosition(0.5f, 0.5f)], BlendTreeDiagram.Points([new GraphPosition(float.NaN, float.NegativeInfinity)]));
    }
}
