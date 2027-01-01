using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector.Animator;
using SDEngine.Editor.Core.Project;
using Xunit;
using static SDEngine.Editor.Tests.BlendTreeSamples;

namespace SDEngine.Editor.Tests.Inspector;

public sealed class BlendTreeInspectorTests
{
    private static readonly AssetDragData s_clip = new(AssetGuid.Parse(AnimatorControllerSamples.WalkGuid), 0, AssetTypeResolver.AnimationClip);

    private static BlendTreeInspectorViewModel Open(AnimatorInspectorFixture fixture, long tree = Outer)
    {
        return new BlendTreeInspectorViewModel(fixture.Document, fixture.Undo, tree, null);
    }

    [Fact]
    public void EveryOperation_IsUndoneOnce()
    {
        // Float が無い Controller でも、木と、足したパラメータを、1 回で戻す。
        var empty = new AnimatorInspectorFixture(Data() with { Parameters = [], States = [Data().States[0]], BlendTrees = [] });
        using var state = new AnimatorStateInspectorViewModel(empty.Document, empty.Undo, Idle, null, (_, _) => { });
        empty.AssertUndoneOnce("木を作る", state.CreateBlendTree);
        Assert.Empty(empty.Data.Parameters);

        var fixture = new AnimatorInspectorFixture(Data());
        using var outer = Open(fixture);
        using var inner = Open(fixture, Inner);
        fixture.AssertUndoneOnce("名前", () => outer.Name = "New");
        fixture.AssertUndoneOnce("種類", () => outer.TypeIndex = 2);
        fixture.AssertUndoneOnce("X", () => inner.ParameterXIndex = 1);
        fixture.AssertUndoneOnce("Y", () => inner.ParameterYIndex = 0);
        fixture.AssertUndoneOnce("Automate", () => outer.AutomaticThresholds = true);
        fixture.AssertUndoneOnce("子を足す", outer.AddMotion);
        fixture.AssertUndoneOnce("木を足す", outer.AddBlendTree);
        fixture.AssertUndoneOnce("消す", () => outer.Children[1].RemoveCommand.Execute(null));
        fixture.AssertUndoneOnce("上へ", () => outer.Children[1].MoveUpCommand.Execute(null));
        fixture.AssertUndoneOnce("下へ", () => outer.Children[1].MoveDownCommand.Execute(null));
        fixture.AssertUndoneOnce("Motion", () => outer.Children[0].AssignMotion(s_clip));
        fixture.AssertUndoneOnce("Motion を空に", () => outer.Children[0].AssignMotion(null));
        fixture.AssertUndoneOnce("しきい値", () => outer.Children[0].Threshold = 5);
        fixture.AssertUndoneOnce("X の位置", () => inner.Children[0].X = 2);
        fixture.AssertUndoneOnce("Y の位置", () => inner.Children[0].Y = 2);
        fixture.AssertUndoneOnce("Speed", () => inner.Children[0].Speed = 2);

        fixture.AssertUnchanged(() =>
        {
            outer.Name = outer.Name;
            outer.Name = string.Empty;
            outer.TypeIndex = outer.TypeIndex;
            outer.ParameterXIndex = outer.ParameterXIndex;
            outer.AutomaticThresholds = false;
            outer.Children[2].Threshold = 1;
            outer.Children[2].AssignMotion(s_clip);
            inner.Children[1].X = 1;
            inner.Children[0].Speed = 1.5f;
        });
    }

    [Fact]
    public void Fields_FollowTheTypeAndTheChild()
    {
        var fixture = new AnimatorInspectorFixture(Data());
        using var tree = Open(fixture);
        Assert.Equal(["1D", "2D Simple Directional", "2D Freeform Directional", "2D Freeform Cartesian"], tree.Types);
        Assert.Equal((true, true, true), (tree.Is1D, tree.CanUseAutomaticThresholds, tree.HasDiagram));
        Assert.All(tree.Children, row => Assert.True(row.CanEditThreshold));
        Assert.Equal([true, false, true], tree.Children.Select(row => row.CanEditSpeed));
        Assert.Equal([AnimatorControllerSamples.IdleGuid, "Turn Tree", AnimatorControllerSamples.WalkGuid], tree.Children.Select(row => row.MotionName));
        Assert.Equal(("0", "1", 3, 0), (tree.MinText, tree.MaxText, tree.Triangles.Count, tree.Points.Count));
        Assert.False(tree.Children[0].MoveUpCommand.CanExecute(null));
        Assert.False(tree.Children[2].MoveDownCommand.CanExecute(null));

        tree.AutomaticThresholds = true;
        Assert.All(tree.Children, row => Assert.False(row.CanEditThreshold));

        tree.TypeIndex = 1;
        Assert.Equal((false, false, true), (tree.Is1D, tree.CanUseAutomaticThresholds, tree.HasDiagram));
        Assert.Equal((0, 3), (tree.Triangles.Count, tree.Points.Count));

        using var inner = Open(fixture, Inner);
        Assert.Equal([true, false], inner.Children.Select(row => row.CanEditSpeed));
        Assert.Equal("None", inner.Children[1].MotionName);

        inner.Children[0].RemoveCommand.Execute(null);
        inner.TypeIndex = 0;
        Assert.Equal((true, false, false), (inner.Is1D, inner.CanUseAutomaticThresholds, inner.HasDiagram));

        var direct = new AnimatorInspectorFixture(With(Tree(false, 0, 1) with { Type = BlendTreeType.Direct }));
        using var last = Open(direct);
        Assert.Equal("Direct（使えない）", last.Types[4]);
        Assert.Equal((4, 5, false, false), (last.TypeIndex, last.Types.Count, last.HasDiagram, last.CanUseAutomaticThresholds));
        last.TypeIndex = 0;
        Assert.Equal((0, 4, true), (last.TypeIndex, last.Types.Count, last.HasDiagram));
    }

    [Fact]
    public void ChangingAThreshold_KeepsTheRowSelected()
    {
        var fixture = new AnimatorInspectorFixture(With(Tree(false, 0, 1, 2)));
        using var tree = Open(fixture);
        tree.SelectedChild = tree.Children[0];
        tree.Children[0].Threshold = 5;
        Assert.Equal(2, tree.SelectedChild?.Index);
        Assert.Equal([1, 2, 5], tree.Children.Select(row => row.Threshold));

        // 選んでいない子を消すと、選んでいた子の新しい番号に移る。
        tree.Children[0].RemoveCommand.Execute(null);
        Assert.Equal(1, tree.SelectedChild?.Index);
        tree.Children[1].RemoveCommand.Execute(null);
        Assert.Null(tree.SelectedChild);
    }

    [Fact]
    public void ZeroSpeed_BecomesSmall()
    {
        var fixture = new AnimatorInspectorFixture(Data());
        using var tree = Open(fixture);
        var row = tree.Children[0];
        row.Speed = 0;
        Assert.Equal(0.01f, row.Speed);
        row.Speed = -1;
        Assert.Equal(-1, row.Speed);
        List<string?> notified = [];
        row.PropertyChanged += (_, e) => notified.Add(e.PropertyName);
        fixture.AssertUnchanged(() => row.Speed = float.NaN);
        Assert.Equal(-1, row.Speed);
        Assert.Contains(nameof(row.Speed), notified);
        Assert.Equal("Speed が有限の数でない", tree.Message);
    }

    [Fact]
    public void MissingParameter_CanBeReplaced()
    {
        var fixture = new AnimatorInspectorFixture(
            With(Tree(false, 0, 1) with { Type = BlendTreeType.SimpleDirectional2D, ParameterX = "Gone", ParameterY = "Count" }));
        using var tree = Open(fixture);
        Assert.Equal(["Speed", "Turn", "Gone（無い）", "Count（Float でない）"], tree.Parameters);
        Assert.Equal((2, 3), (tree.ParameterXIndex, tree.ParameterYIndex));
        Assert.Equal(0, fixture.Undo.UndoCount);

        tree.ParameterXIndex = 1;
        tree.ParameterYIndex = 0;
        Assert.Equal(("Turn", "Speed"), (fixture.Data.BlendTrees[0].ParameterX, fixture.Data.BlendTrees[0].ParameterY));
        Assert.Equal(["Speed", "Turn"], tree.Parameters);
        Assert.Equal((1, 0), (tree.ParameterXIndex, tree.ParameterYIndex));
    }

    [Fact]
    public void EqualPositions_ShowTheNotice()
    {
        var fixture = new AnimatorInspectorFixture(With(Tree(false, 0, 1)));
        using var tree = Open(fixture);
        Assert.Empty(tree.Notice);
        tree.TypeIndex = 3;
        Assert.Equal("Two or more of the positions are too close to each other.", tree.Notice);
        tree.Children[1].X = 0.5f;
        Assert.Empty(tree.Notice);
    }

    [Fact]
    public void StateInspector_ShowsTheTree()
    {
        Assert.Equal((false, AnimatorControllerSamples.IdleGuid), Show(IdleClip));
        Assert.Equal((true, "Move Tree"), Show(Local(Outer)));
        Assert.Equal((false, "Missing"), Show(Local(999)));
        Assert.Equal((false, "None"), Show(null));

        static (bool, string) Show(AnimatorMotionReference? motion)
        {
            var data = Data();
            var fixture = new AnimatorInspectorFixture(data with { States = [data.States[0] with { Motion = motion }, data.States[1]] });
            using var state = new AnimatorStateInspectorViewModel(fixture.Document, fixture.Undo, Idle, null, (_, _) => { });
            return (state.HasBlendTree, state.MotionName);
        }
    }
}
