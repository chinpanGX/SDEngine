using SDEngine.Editor.Core.Animator;
using SDEngine.Editor.Core.Assets;
using Xunit;

namespace SDEngine.Editor.Tests.Animator;

/// <summary>Animator の図の、矢印の点と当たり判定、移動と拡大。</summary>
public sealed class AnimatorGraphGeometryTests
{
    private static AnimatorTransitionData To(long fileId, long? destination)
    {
        return new AnimatorTransitionData { FileId = fileId, Destination = destination };
    }

    // A から B へ 2 本、B から A へ 1 本。
    private static AnimatorControllerData Opposite()
    {
        return new AnimatorControllerData
        {
            States =
            [
                new AnimatorStateData { FileId = 1, Name = "A", Position = new GraphPosition(0, 300), Transitions = [To(11, 2), To(12, 2)] },
                new AnimatorStateData { FileId = 2, Name = "B", Position = new GraphPosition(400, 300), Transitions = [To(21, 1)] },
            ],
        };
    }

    private static double Distance(GraphPosition a, GraphPosition b)
    {
        return Math.Sqrt(((a.X - b.X) * (a.X - b.X)) + ((a.Y - b.Y) * (a.Y - b.Y)));
    }

    private static GraphPosition Middle(AnimatorEdge edge)
    {
        return AnimatorGraphGeometry.Arrow(edge).Point;
    }

    [Fact]
    public void Edges_OfOppositeTransitions_DoNotOverlap()
    {
        var edges = AnimatorGraphGeometry.CreateEdges(Opposite());

        Assert.Equal([11L, 12L, 21L], edges.Select(edge => edge.FileId));
        Assert.Equal(TransitionOwner.State(1), edges[0].Owner);
        Assert.Equal(TransitionOwner.State(2), edges[2].Owner);
        Assert.True(Distance(Middle(edges[0]), Middle(edges[1])) >= 10);
        Assert.True(Distance(Middle(edges[0]), Middle(edges[2])) >= 10);
        Assert.True(Distance(Middle(edges[1]), Middle(edges[2])) >= 10);
        // 進む向きの右（Y は下が正）へ、1 本目は 6、2 本目は 18 だけ離れる。
        Assert.Equal(new GraphPosition(300, 326), Middle(edges[0]));
        Assert.Equal(new GraphPosition(300, 338), Middle(edges[1]));
        Assert.Equal(new GraphPosition(300, 314), Middle(edges[2]));
    }

    [Fact]
    public void HitTest_PicksTheNearestEdge()
    {
        var edges = AnimatorGraphGeometry.CreateEdges(Opposite());

        foreach (var edge in edges)
        {
            Assert.Same(edge, AnimatorGraphGeometry.HitTest(edges, Middle(edge), 3));
        }
        Assert.Null(AnimatorGraphGeometry.HitTest(edges, new GraphPosition(300, 450), 3));
    }

    [Fact]
    public void DefaultStateEdge_CannotBeSelected()
    {
        var sample = AnimatorControllerSamples.Full().Data;
        var edges = AnimatorGraphGeometry.CreateEdges(sample);
        var line = edges[0];
        Assert.Equal(0, line.FileId);
        var middle = Middle(line);
        var entry = Assert.Single(edges, edge => edge.FileId == 301);

        Assert.Equal(6, Distance(middle, Middle(entry)), 3);
        Assert.Null(AnimatorGraphGeometry.HitTest(edges, middle, 3));
        Assert.Same(entry, AnimatorGraphGeometry.HitTest(edges, middle, 10));

        var withoutEntry = AnimatorGraphGeometry.CreateEdges(sample with { EntryTransitions = [] });
        Assert.Equal(0, withoutEntry[0].FileId);
        Assert.Null(AnimatorGraphGeometry.HitTest(withoutEntry, middle, 10));
    }

    [Fact]
    public void DanglingStates_AreNotDrawn()
    {
        var sample = AnimatorControllerSamples.Full().Data;
        var idle = sample.States[0];
        var dangling = sample with
        {
            States = [idle with { Transitions = [idle.Transitions[0] with { Destination = 999 }] }, sample.States[1], sample.States[2]],
            EntryTransitions = [sample.EntryTransitions[0] with { Destination = 999 }],
            DefaultState = 999,
        };

        var edges = AnimatorGraphGeometry.CreateEdges(dangling);

        // 行き先の状態が無い遷移は、点の無い矢印で返る。描かれるのは、点のあるものだけ。
        Assert.Equal([202L, 203L], edges.Where(edge => edge.Points.Count > 0).Select(edge => edge.FileId));
    }

    [Fact]
    public void EdgeWithoutDestination_HasNoPoints()
    {
        var data = new AnimatorControllerData
        {
            States = [new AnimatorStateData { FileId = 1, Name = "A", Position = new GraphPosition(300, 300), Transitions = [To(11, 999)] }],
        };

        var edges = AnimatorGraphGeometry.CreateEdges(data);

        var edge = Assert.Single(edges);
        Assert.Equal((TransitionOwner.State(1), 11L), (edge.Owner, edge.FileId));
        Assert.Empty(edge.Points);
        Assert.Null(AnimatorGraphGeometry.HitTest(edges, new GraphPosition(0, 0), float.MaxValue));
        Assert.Null(AnimatorGraphGeometry.HitTest(edges, new GraphPosition(400, 320), 10));
    }

    [Fact]
    public void Edges_AreInTheDrawingOrder()
    {
        var edges = AnimatorGraphGeometry.CreateEdges(AnimatorControllerSamples.Full().Data);

        Assert.Equal([0L, 201L, 202L, 203L, 301L], edges.Select(edge => edge.FileId));
        Assert.Equal(TransitionOwner.AnyState, edges[3].Owner);
        Assert.Equal(TransitionOwner.Entry, edges[4].Owner);
    }

    [Fact]
    public void SelfTransition_LeavesAndReturnsAtTheBottomEdge()
    {
        var data = new AnimatorControllerData
        {
            States = [new AnimatorStateData { FileId = 1, Name = "A", Position = new GraphPosition(0, 0), Transitions = [To(11, 1), To(12, 1)] }],
        };

        var edges = AnimatorGraphGeometry.CreateEdges(data);

        Assert.Equal(
            [new GraphPosition(120, 40), new GraphPosition(120, 64), new GraphPosition(80, 64), new GraphPosition(80, 40)], edges[0].Points);
        Assert.Equal(
            [new GraphPosition(128, 40), new GraphPosition(128, 76), new GraphPosition(72, 76), new GraphPosition(72, 40)], edges[1].Points);
        Assert.Equal(new GraphPosition(100, 64), Middle(edges[0]));
    }

    [Fact]
    public void ZoomAt_KeepsThePointUnderTheCursor()
    {
        var viewport = new AnimatorGraphViewport();
        viewport.SetSize(800, 400);
        viewport.Pan(37, -12);
        var point = viewport.ToGraph(200, 100);

        for (var i = 0; i < 20; i++)
        {
            viewport.ZoomAt(200, 100, 1.1);
            AssertNear(point, viewport.ToGraph(200, 100));
        }
        Assert.Equal(2, viewport.Zoom, 6);
        for (var i = 0; i < 60; i++)
        {
            viewport.ZoomAt(200, 100, 1 / 1.1);
            AssertNear(point, viewport.ToGraph(200, 100));
        }
        Assert.Equal(0.25, viewport.Zoom, 6);
    }

    [Fact]
    public void FrameAll_WaitsForTheSize()
    {
        var viewport = new AnimatorGraphViewport();
        viewport.FrameAll(AnimatorControllerSamples.Full().Data);
        Assert.Equal(1, viewport.Zoom);

        viewport.SetSize(800, 400);
        Assert.Equal(1, viewport.Zoom);
        Assert.Equal(65, viewport.OffsetX, 6);
        Assert.Equal(80, viewport.OffsetY, 6);

        viewport.SetSize(400, 200);
        Assert.Equal(1, viewport.Zoom);
        Assert.Equal(65, viewport.OffsetX, 6);
        Assert.Equal(80, viewport.OffsetY, 6);
    }

    [Fact]
    public void FrameAll_FitsWithTheMargin()
    {
        var sample = AnimatorControllerSamples.Full().Data;
        var viewport = new AnimatorGraphViewport();
        viewport.SetSize(400, 200);
        viewport.FrameAll(sample);
        Assert.Equal(368.0 / 650.0, viewport.Zoom, 4);
        AssertNear(new GraphPosition(335, 120), viewport.ToGraph(200, 100));

        var far = sample with { States = [sample.States[0], sample.States[1], sample.States[2] with { Position = new GraphPosition(5000, 200) }] };
        viewport.SetSize(800, 400);
        viewport.FrameAll(far);
        Assert.Equal(0.25, viewport.Zoom);
        AssertNear(new GraphPosition(2605, 120), viewport.ToGraph(400, 200));

        // 図が余白の合計以下でも、0 で割らずに下限で止まる。
        viewport.SetSize(20, 20);
        viewport.FrameAll(sample);
        Assert.Equal(0.25, viewport.Zoom);
    }

    private static void AssertNear(GraphPosition expected, GraphPosition actual)
    {
        Assert.True(Distance(expected, actual) <= 0.01, $"{expected} と {actual} が離れている");
    }

    [Fact]
    public void TakeFraction_MeasuresTheWholeLength()
    {
        // 自分への遷移と同じ形。全長は 100。
        GraphPosition[] points = [new(0, 0), new(0, 30), new(-40, 30), new(-40, 0)];

        Assert.Empty(AnimatorGraphGeometry.TakeFraction(points, 0));
        Assert.Empty(AnimatorGraphGeometry.TakeFraction([], 0.5));
        Assert.Empty(AnimatorGraphGeometry.TakeFraction([new(1, 1)], 0.5));
        Assert.Equal([new(0, 0), new(0, 30)], AnimatorGraphGeometry.TakeFraction(points, 0.3));
        Assert.Equal([new(0, 0), new(0, 30), new(-20, 30)], AnimatorGraphGeometry.TakeFraction(points, 0.5));
        Assert.Equal(points, AnimatorGraphGeometry.TakeFraction(points, 1));
        Assert.Equal(points, AnimatorGraphGeometry.TakeFraction(points, 1.5));
    }
}
