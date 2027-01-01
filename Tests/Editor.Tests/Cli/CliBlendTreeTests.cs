using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using Xunit;

namespace SDEngine.Editor.Tests.Cli;

// blendtree（Animator Controller の中の Blend Tree の編集）。
public sealed class CliBlendTreeTests : IDisposable
{
    private const string AssetPath = "Assets/blend_tree_sample.controller";
    private const string IdlePath = "Assets/Motions/Idle/idle_loop.vrma";
    private const string WalkPath = "Assets/Motions/Walk/walk_normal_002.vrma";

    private const string MoveJson = """
        {
          "name": "Move", "motion": "BlendTree",
          "blendTree": {
            "name": "Move Tree", "type": "Simple1D", "parameterX": "Speed", "parameterY": "Speed", "automaticThresholds": false,
            "children": [
              { "index": 0, "motion": "Assets/Motions/Idle/idle_loop.vrma", "threshold": 0, "x": 0, "y": 0, "speed": 1 },
              { "index": 1, "motion": "BlendTree", "blendTree": {
                  "name": "Turn Tree", "type": "FreeformCartesian2D", "parameterX": "Speed", "parameterY": "Turn", "automaticThresholds": true,
                  "children": [
                    { "index": 0, "motion": "Assets/Motions/Walk/walk_normal_002.vrma", "threshold": -1, "x": 0, "y": 0, "speed": 1.5 },
                    { "index": 1, "motion": null, "threshold": 3, "x": 1, "y": -0.5, "speed": 1 }
                  ]
                }, "threshold": 0.5, "x": 0, "y": 0, "speed": 1 },
              { "index": 2, "motion": "Assets/Motions/Walk/walk_normal_002.vrma", "threshold": 1, "x": 0, "y": 0, "speed": -2 }
            ]
          },
          "speed": 1, "speedParameter": null, "loop": true, "x": 300, "y": 100, "transitions": []
        }
        """;

    private static readonly Dictionary<string, Case> s_cases = new()
    {
        ["set name"] = new(["set", "name", "New Name"], (data, tree) => BlendTreeEdit.SetTree(data, tree, value => value with { Name = "New Name" })),
        ["set type"] = new(["set", "type", "FreeformDirectional2D"],
            (data, tree) => BlendTreeEdit.SetTree(data, tree, value => value with { Type = BlendTreeType.FreeformDirectional2D })),
        ["set parameterX"] = new(["set", "parameterX", "Turn"], (data, tree) => BlendTreeEdit.SetTree(data, tree, value => value with { ParameterX = "Turn" })),
        ["set parameterY"] = new(["set", "parameterY", "Speed"],
            (data, tree) => BlendTreeEdit.SetTree(data, tree, value => value with { ParameterY = "Speed" }), OuterChanges: false),
        ["set automaticThresholds"] = new(["set", "automaticThresholds", "true"],
            (data, tree) => BlendTreeEdit.SetAutomaticThresholds(data, tree, true), Nested: false),
        ["add-child"] = new(["add-child"], (data, tree) => BlendTreeEdit.AddChild(data, tree, null)),
        ["add-child clip"] = new(["add-child", "--clip", WalkPath], (data, tree) => BlendTreeEdit.AddChild(data, tree, BlendTreeSamples.WalkClip)),
        ["remove-child"] = new(["remove-child", "1"], (data, tree) => BlendTreeEdit.RemoveChild(data, tree, 1)),
        ["move-child"] = new(["move-child", "0", "1"], (data, tree) => BlendTreeEdit.MoveChild(data, tree, 0, 1)),
        ["set-child clip"] = new(["set-child", "1", "clip", IdlePath],
            (data, tree) => BlendTreeEdit.SetChild(data, tree, 1, child => child with { Motion = BlendTreeSamples.IdleClip })),
        ["set-child no clip"] = new(["set-child", "0", "clip", ""],
            (data, tree) => BlendTreeEdit.SetChild(data, tree, 0, child => child with { Motion = null })),
        ["set-child threshold"] = new(["set-child", "0", "threshold", "5"],
            (data, tree) => BlendTreeEdit.SetThreshold(data, tree, 0, 5).Data, Nested: false),
        ["set-child x"] = new(["set-child", "0", "x", "0.25"],
            (data, tree) => BlendTreeEdit.SetChild(data, tree, 0, child => child with { Position = new GraphPosition(0.25f, 0) })),
        ["set-child y"] = new(["set-child", "0", "y", "-2"],
            (data, tree) => BlendTreeEdit.SetChild(data, tree, 0, child => child with { Position = new GraphPosition(0, -2) })),
        ["set-child speed"] = new(["set-child", "0", "speed", "0"],
            (data, tree) => BlendTreeEdit.SetChild(data, tree, 0, child => child with { Speed = 0.01f })),
    };

    private readonly CliTestHost _host = new();
    private readonly string _before = AnimatorControllerSerializer.Write(BlendTreeSamples.Document(BlendTreeSamples.Data()));

    public CliBlendTreeTests()
    {
        foreach (var motion in new[] { IdlePath, WalkPath })
        {
            Directory.CreateDirectory(Path.GetDirectoryName(_host.PathOf(motion))!);
            foreach (var path in new[] { motion, motion + ".meta" })
            {
                File.Copy(Path.Combine(RepoFile.Root, "Samples", "Demo", path), _host.PathOf(path));
            }
        }
        Reset();
    }

    public static TheoryData<string> CaseNames => [.. s_cases.Keys];

    public void Dispose()
    {
        _host.Dispose();
    }

    [Theory]
    [MemberData(nameof(CaseNames))]
    public void EveryVerb_WritesTheFile(string name)
    {
        var (words, change, outerChanges, nested) = s_cases[name];
        string[] args = ["blendtree", words[0], AssetPath, "Move", .. words[1..]];
        Check(args, data => change(data, BlendTreeSamples.Outer), outerChanges);
        if (nested)
        {
            Check([.. args, "--tree", "1"], data => change(data, BlendTreeSamples.Inner), true);
        }
    }

    [Fact]
    public void NewTrees_AreWritten()
    {
        // 新しい番号は乱数なので、書いたファイルから読む。
        CheckNew(["create", AssetPath, "Idle"], data => data.States[0].Motion!.FileId, (data, tree) => BlendTreeEdit.Create(data, BlendTreeSamples.Idle, tree));
        CheckNew(["add-child", AssetPath, "Move", "--nested"], data => LastChild(data, BlendTreeSamples.Outer),
            (data, tree) => BlendTreeEdit.AddBlendTree(data, BlendTreeSamples.Outer, tree));
        CheckNew(["add-child", AssetPath, "Move", "--nested", "--tree", "1"], data => LastChild(data, BlendTreeSamples.Inner),
            (data, tree) => BlendTreeEdit.AddBlendTree(data, BlendTreeSamples.Inner, tree));

        static long LastChild(AnimatorControllerData data, long tree) => BlendTreeEdit.Find(data, tree).Children[^1].Motion!.FileId;

        void CheckNew(string[] args, Func<AnimatorControllerData, long> newTree, Func<AnimatorControllerData, long, AnimatorControllerData> change)
        {
            Reset();
            Run(["blendtree", .. args]);
            var tree = newTree(Read());
            Assert.NotEqual(0, tree);
            Assert.DoesNotContain($"&{tree}\n", _before, StringComparison.Ordinal);
            AssertFile(data => change(data, tree));
        }
    }

    [Fact]
    public void List_ShowsTheTree()
    {
        var states = Run("animator", "list", AssetPath)["states"]!.AsArray();
        Assert.Equal(JsonNode.Parse(MoveJson)!.ToJsonString(), states[1]!.ToJsonString());
        Assert.False(states[0]!.AsObject().ContainsKey("blendTree"));
    }

    [Theory]
    [InlineData(true, 5)]
    [InlineData(false, 16)]
    public void List_ShowsEachTreeOnce(bool isCyclic, int count)
    {
        Assert.Equal((count, string.Empty), ListTrees(isCyclic ? BlendTreeSamples.Cyclic() : BlendTreeSamples.Doubling()));
    }

    [Fact]
    public void List_StopsAtTheDepthOfJson()
    {
        var (count, warning) = ListTrees(BlendTreeSamples.Linked(100, i => i < 99 ? [i + 1] : []));
        Assert.Equal(20, count);
        Assert.Contains("Tree 20", warning, StringComparison.Ordinal);
    }

    [Theory]
    [InlineData(1, "add-child", "Idle")]
    [InlineData(1, "add-child", "Move", "--tree", "0")]
    [InlineData(1, "add-child", "Move", "--tree", "9")]
    [InlineData(1, "add-child", "Move", "--tree", "a")]
    [InlineData(1, "remove-child", "Move", "9")]
    [InlineData(1, "move-child", "Move", "0", "9")]
    [InlineData(1, "set-child", "Move", "9", "x", "1")]
    [InlineData(1, "set-child", "Move", "0", "position", "1")]
    [InlineData(1, "add-child", "Move", "--clip", "Assets/Image.png")]
    [InlineData(2, "add-child", "Move", "--clip", WalkPath, "--nested")]
    [InlineData(1, "set", "Move", "type", "Direct")]
    [InlineData(1, "set", "Move", "type", "1")]
    [InlineData(1, "set", "Move", "color", "1")]
    public void BadInput_ChangesNothing(int exitCode, string verb, params string[] rest)
    {
        var result = _host.Run(["blendtree", verb, AssetPath, .. rest]);
        Assert.Equal(exitCode, result.ExitCode);
        Assert.NotEmpty(result.Error);
        Assert.Equal(_before, File.ReadAllText(_host.PathOf(AssetPath)));
    }

    private (int Count, string Warning) ListTrees(AnimatorControllerData data)
    {
        File.WriteAllText(_host.PathOf(AssetPath), AnimatorControllerSerializer.Write(BlendTreeSamples.Document(data)));
        var result = _host.Run("animator", "list", AssetPath);
        Assert.True(result.ExitCode == 0, result.Error);
        Assert.NotNull(JsonNode.Parse(result.Output));
        return (result.Output.Split("\"blendTree\":").Length - 1, result.Error);
    }

    private void Check(string[] args, Func<AnimatorControllerData, AnimatorControllerData> change, bool changes)
    {
        Reset();
        var output = Run(args);
        AssertFile(change);
        Assert.Equal(changes, File.ReadAllText(_host.PathOf(AssetPath)) != _before);
        Assert.Equal(Run("animator", "list", AssetPath).ToJsonString(), output.ToJsonString());
    }

    private void AssertFile(Func<AnimatorControllerData, AnimatorControllerData> change)
    {
        // CLI と同じく、読んだ文書を変えて書く。
        var expected = AnimatorControllerSerializer.Read(_before, AssetPath);
        expected.Apply(change(expected.Data), 1);
        Assert.Equal(AnimatorControllerSerializer.Write(expected), File.ReadAllText(_host.PathOf(AssetPath)));
    }

    private void Reset()
    {
        File.WriteAllText(_host.PathOf(AssetPath), _before);
    }

    private AnimatorControllerData Read()
    {
        return AnimatorControllerSerializer.ReadFile(_host.PathOf(AssetPath)).Data;
    }

    private JsonNode Run(params string[] args)
    {
        var result = _host.Run(args);
        Assert.True(result.ExitCode == 0, result.Error);
        return JsonNode.Parse(result.Output)!;
    }

    private sealed record Case(
        string[] Words, Func<AnimatorControllerData, long, AnimatorControllerData> Change, bool OuterChanges = true, bool Nested = true);
}
