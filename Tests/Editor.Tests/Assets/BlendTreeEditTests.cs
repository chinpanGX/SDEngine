using SDEngine.Editor.Core.Assets;
using Xunit;
using static SDEngine.Editor.Tests.BlendTreeSamples;

namespace SDEngine.Editor.Tests;

public sealed class BlendTreeEditTests
{
    private const long NewTree = 503;

    private static readonly float[] s_zero = [0];

    [Fact]
    public void Create_UsesTheFirstFloat()
    {
        var idle = Data() with { States = [Data().States[0]], BlendTrees = [] };
        var count = idle.Parameters[2];

        var two = BlendTreeEdit.Create(idle with { Parameters = [count, idle.Parameters[1], idle.Parameters[0]] }, Idle, NewTree);
        Assert.Equal(3, two.Parameters.Count);
        AssertCreated(two, "Turn");

        var none = BlendTreeEdit.Create(idle with { Parameters = [count] }, Idle, NewTree);
        Assert.Equal(["Count", "Blend"], none.Parameters.Select(parameter => parameter.Name));
        Assert.Equal(new AnimatorParameterData { Name = "Blend", Type = AnimatorParameterType.Float }, none.Parameters[1]);
        AssertCreated(none, "Blend");

        var taken = BlendTreeEdit.Create(idle with { Parameters = [count with { Name = "Blend" }] }, Idle, NewTree);
        Assert.Equal(["Blend", "Blend 0"], taken.Parameters.Select(parameter => parameter.Name));
        AssertCreated(taken, "Blend 0");

        static void AssertCreated(AnimatorControllerData data, string parameter)
        {
            Assert.Equal(Local(NewTree), data.States[0].Motion);
            var tree = Assert.Single(data.BlendTrees);
            Assert.Empty(tree.Children);
            Assert.Equal(
                new BlendTreeData { FileId = NewTree, Name = "Blend Tree", ParameterX = parameter, ParameterY = parameter },
                tree with { Children = new BlendTreeData { FileId = 0 }.Children });
        }
    }

    [Fact]
    public void AddBlendTree_UsesTheParametersOfTheParent()
    {
        var data = BlendTreeEdit.AddBlendTree(Data(), Inner, NewTree);
        Assert.Equal(Local(NewTree), Find(data, Inner).Children[2].Motion);
        var tree = Find(data, NewTree);
        Assert.Equal(("BlendTree", BlendTreeType.Simple1D, "Speed", "Turn", 0), (tree.Name, tree.Type, tree.ParameterX, tree.ParameterY, tree.Children.Count));
    }

    [Fact]
    public void AutomaticThresholds_AreSpreadAgain()
    {
        var data = With(Tree(true));
        data = BlendTreeEdit.AddChild(data, Outer, IdleClip);
        Assert.Equal(s_zero, Thresholds(data));
        data = BlendTreeEdit.AddChild(data, Outer, WalkClip);
        Assert.Equal([0, 1], Thresholds(data));
        data = BlendTreeEdit.AddChild(data, Outer, null);
        Assert.Equal([0, 0.5f, 1], Thresholds(data));
        Assert.Equal([0, 0.5f, 1], Thresholds(BlendTreeEdit.MoveChild(data, Outer, 0, 2)));
        Assert.Equal([0, 1], Thresholds(BlendTreeEdit.RemoveChild(data, Outer, 1)));
        Assert.Equal(new BlendTreeChildData { Threshold = 1 }, Find(data, Outer).Children[2]);

        var on = BlendTreeEdit.SetAutomaticThresholds(With(Tree(false, -2, 0.5f, 0.7f, 1)), Outer, true);
        Assert.True(Find(on, Outer).AutomaticThresholds);
        Assert.Equal([-2, -1, 0, 1], Thresholds(on));
    }

    [Fact]
    public void ManualRange_FollowsTheRemainingChildren()
    {
        var data = BlendTreeEdit.RemoveChild(With(Tree(false, 2, 7)), Outer, 0);
        Assert.Equal((7, 7), Range(data));
        data = BlendTreeEdit.RemoveChild(data, Outer, 0);
        Assert.Equal((7, 7), Range(data));
        data = BlendTreeEdit.AddChild(data, Outer, null);
        Assert.Equal(s_zero, Thresholds(data));
        Assert.Equal((0, 0), Range(data));
    }

    [Fact]
    public void ManualThresholds_StaySorted()
    {
        var (last, index) = BlendTreeEdit.SetThreshold(With(Tree(false, 0, 1, 2)), Outer, 0, 5);
        Assert.Equal([1, 2, 5], Thresholds(last));
        Assert.Equal([2, 3, 1], Speeds(last));
        Assert.Equal(2, index);
        Assert.Equal((1, 5), Range(last));

        (var equal, index) = BlendTreeEdit.SetThreshold(With(Tree(false, 0, 1, 2)), Outer, 1, 2);
        Assert.Equal([0, 2, 2], Thresholds(equal));
        Assert.Equal([1, 2, 3], Speeds(equal));
        Assert.Equal(1, index);

        var wide = BlendTreeEdit.AddChild(With(Tree(false, 0, 2, 7)), Outer, null);
        Assert.Equal(12, Thresholds(wide)[3]);
        Assert.Equal((0, 12), Range(wide));
        Assert.Equal([1, 1, 1], Thresholds(BlendTreeEdit.AddChild(With(Tree(false, 1, 1)), Outer, null)));
        Assert.Equal([3, 1], Thresholds(BlendTreeEdit.AddChild(With(Tree(false, 3)), Outer, null)));
    }

    // 根の子 1 と、木 1 の子 0 が、同じ木 2 を指す。ランタイムは、根に近いほうを使う。
    [Fact]
    public void OpenChildren_UseTheChildNearestToTheRoot()
    {
        int[][] children = [[1, 2], [2], []];
        var data = Linked(3, i => children[i]);
        Assert.Equal([(Outer, 0), (Outer, 1)], BlendTreeEdit.OpenChildren(data, Local(Outer)).Order());
        Assert.Empty(BlendTreeEdit.OpenChildren(data, IdleClip));
    }

    [Fact]
    public void MoveChild_KeepsTheThresholdsInPlace()
    {
        var moved = BlendTreeEdit.MoveChild(With(Tree(false, 0, 2, 7)), Outer, 0, 2);
        Assert.Equal([0, 2, 7], Thresholds(moved));
        Assert.Equal([2, 3, 1], Speeds(moved));

        var flat = BlendTreeEdit.MoveChild(Data(), Inner, 0, 1);
        Assert.Equal([new GraphPosition(1, -0.5f), default], Find(flat, Inner).Children.Select(child => child.Position));
        Assert.Equal([null, WalkClip], Find(flat, Inner).Children.Select(child => child.Motion));
    }

    [Fact]
    public void RemovedTrees_AreNotWritten()
    {
        var shared = Data();
        shared = shared with { States = [shared.States[0] with { Motion = Local(Outer) }, shared.States[1]] };
        AssertTrees(Data(), data => BlendTreeEdit.RemoveChild(data, Outer, 1), Outer);
        AssertTrees(Data(), data => BlendTreeEdit.SetChild(data, Outer, 1, child => child with { Motion = WalkClip }), Outer);
        AssertTrees(Data(), data => AnimatorControllerEdit.SetState(data, Move, state => state with { Motion = IdleClip }));
        AssertTrees(Data(), data => AnimatorControllerEdit.RemoveState(data, Move));
        AssertTrees(shared, data => AnimatorControllerEdit.SetState(data, Move, state => state with { Motion = null }), Outer, Inner);
        AssertTrees(Data(), data => BlendTreeEdit.Create(data, Move, NewTree), NewTree);
        AssertTrees(shared, data => BlendTreeEdit.Create(data, Move, NewTree), Outer, Inner, NewTree);

        static void AssertTrees(
            AnimatorControllerData data, Func<AnimatorControllerData, AnimatorControllerData> change, params long[] expected)
        {
            // 読んだファイルの木が、書いたファイルに残らないことを見る。
            var document = AnimatorControllerSerializer.Read(Text(data), "blend_tree_sample.controller");
            document.Apply(change(document.Data), 1);
            Assert.Equal(expected, document.Data.BlendTrees.Select(tree => tree.FileId));
            var text = AnimatorControllerSerializer.Write(document);
            Assert.Equal(expected, AnimatorControllerSerializer.Read(text).Data.BlendTrees.Select(tree => tree.FileId).Order());
            Assert.Equal(expected.Length, text.Split("--- !u!206 &").Length - 1);
        }
    }

    [Fact]
    public void Parameters_FollowTheTrees()
    {
        var renamed = AnimatorControllerEdit.RenameParameter(Data(), "Speed", "Pace");
        Assert.Equal(("Pace", "Pace"), (Find(renamed, Outer).ParameterX, Find(renamed, Outer).ParameterY));
        Assert.Equal(("Pace", "Turn"), (Find(renamed, Inner).ParameterX, Find(renamed, Inner).ParameterY));

        AssertRefused(Data(), data => AnimatorControllerEdit.RemoveParameter(data, "Turn"),
            "パラメータ Turn は使われている: Blend Tree Turn Tree の Parameter");
        AssertRefused(Data(), data => AnimatorControllerEdit.RemoveParameter(data, "Speed"),
            "パラメータ Speed は使われている: Blend Tree Move Tree の Parameter、Blend Tree Turn Tree の Parameter");

        var line = BlendTreeEdit.SetTree(Data(), Inner, tree => tree with { Type = BlendTreeType.Simple1D });
        Assert.Equal(["Speed", "Count"], AnimatorControllerEdit.RemoveParameter(line, "Turn").Parameters.Select(parameter => parameter.Name));
    }

    [Fact]
    public void RefusedValues_ChangeNothing()
    {
        var automatic = With(Tree(true, 0, 1));
        AssertRefused(Data(), data => BlendTreeEdit.AddChild(data, 999, null), "Blend Tree が無い: 999");
        AssertRefused(Data(), data => BlendTreeEdit.RemoveChild(data, Inner, 5), "子の番号が無い: 5（Blend Tree の子は 2 個）");
        AssertRefused(Data(), data => BlendTreeEdit.MoveChild(data, Inner, 0, 2), "子の番号が無い: 2（Blend Tree の子は 2 個）");
        AssertRefused(Data(), data => BlendTreeEdit.SetChild(data, Inner, -1, child => child), "子の番号が無い: -1（Blend Tree の子は 2 個）");
        AssertRefused(Data(), data => BlendTreeEdit.SetThreshold(data, Outer, 3, 0).Data, "子の番号が無い: 3（Blend Tree の子は 3 個）");
        AssertRefused(Data(), data => BlendTreeEdit.SetTree(data, Outer, tree => tree with { ParameterX = "None" }), "Blend Tree のパラメータが無い: None");
        AssertRefused(Data(), data => BlendTreeEdit.SetTree(data, Outer, tree => tree with { ParameterY = "Count" }), "Blend Tree のパラメータが Float でない: Count");
        AssertRefused(Data(), data => BlendTreeEdit.SetTree(data, Outer, tree => tree with { Type = BlendTreeType.Direct }), "Direct は使えない");
        AssertRefused(Data(), data => BlendTreeEdit.SetTree(data, Outer, tree => tree with { Name = string.Empty }), "Blend Tree の名前が空");
        AssertRefused(automatic, data => BlendTreeEdit.SetThreshold(data, Outer, 0, 2).Data, "Automate Thresholds がオンのあいだは、しきい値を変えられない");
        foreach (var value in new[] { float.NaN, float.PositiveInfinity })
        {
            AssertRefused(Data(), data => BlendTreeEdit.SetThreshold(data, Outer, 0, value).Data, "しきい値が有限の数でない");
            AssertRefused(Data(), data => BlendTreeEdit.SetChild(data, Inner, 0, child => child with { Position = new GraphPosition(0, value) }), "位置が有限の数でない");
            AssertRefused(Data(), data => BlendTreeEdit.SetChild(data, Inner, 0, child => child with { Speed = value }), "Speed が有限の数でない");
        }

        // 無い名前が残っていても、ほかの項目は変えられる。
        var missing = With(Tree(true) with { ParameterX = "None", ParameterY = "Count" });
        Assert.Equal("New", Find(BlendTreeEdit.SetTree(missing, Outer, tree => tree with { Name = "New" }), Outer).Name);
        Assert.Equal(0.01f, Find(BlendTreeEdit.SetChild(Data(), Inner, 0, child => child with { Speed = 0 }), Inner).Children[0].Speed);
    }

    [Theory]
    [InlineData(BlendTreeType.Simple1D, 0, "Automate Thresholds は、子が 2 つ以上で使える（Blend Tree の子は 0 個）")]
    [InlineData(BlendTreeType.Simple1D, 1, "Automate Thresholds は、子が 2 つ以上で使える（Blend Tree の子は 1 個）")]
    [InlineData(BlendTreeType.SimpleDirectional2D, 2, "Automate Thresholds は、1D だけで使える")]
    public void AutomaticThresholds_NeedA1DTreeWithTwoChildren(BlendTreeType type, int count, string message)
    {
        foreach (var value in new[] { false, true })
        {
            var data = With(Tree(!value, [.. Enumerable.Range(0, count).Select(i => (float)i)]) with { Type = type });
            AssertRefused(data, before => BlendTreeEdit.SetAutomaticThresholds(before, Outer, value), message);
            Assert.Same(data, BlendTreeEdit.SetAutomaticThresholds(data, Outer, !value));
        }
    }

    private static BlendTreeData Find(AnimatorControllerData data, long tree) => BlendTreeEdit.Find(data, tree);

    private static float[] Thresholds(AnimatorControllerData data) => [.. Find(data, Outer).Children.Select(child => child.Threshold)];

    private static float[] Speeds(AnimatorControllerData data) => [.. Find(data, Outer).Children.Select(child => child.Speed)];

    private static (float Min, float Max) Range(AnimatorControllerData data) => (Find(data, Outer).MinThreshold, Find(data, Outer).MaxThreshold);

    private static string Text(AnimatorControllerData data) => AnimatorControllerSerializer.Write(Document(data));

    private static void AssertRefused(
        AnimatorControllerData data, Func<AnimatorControllerData, AnimatorControllerData> change, string message)
    {
        var before = Text(data);
        Assert.Equal(message, Assert.Throws<AnimatorControllerEditException>(() => change(data)).Message);
        Assert.Equal(before, Text(data));
    }
}
