using SDEngine.Editor.Core.Assets;
using Xunit;

namespace SDEngine.Editor.Tests;

// C++ の AnimatorBlendTreeFileTests と同じ見本（Tests/Data/AnimatorController/blend_tree_sample.controller）を使う。
internal static class BlendTreeSamples
{
    public const long Idle = 101;
    public const long Move = 102;
    public const long Outer = 501;
    public const long Inner = 502;

    public static readonly AnimatorMotionReference IdleClip = new(0, AnimatorControllerSamples.IdleGuid, 3);
    public static readonly AnimatorMotionReference WalkClip = new(0, AnimatorControllerSamples.WalkGuid, 3);

    public static AnimatorControllerDocument Sample()
    {
        return Document(Data());
    }

    public static AnimatorControllerDocument Document(AnimatorControllerData data)
    {
        return new AnimatorControllerDocument("blend_tree_sample.controller", data, 401);
    }

    public static AnimatorControllerData Data()
    {
        return new AnimatorControllerData
        {
            Parameters =
            [
                new AnimatorParameterData { Name = "Speed", Type = AnimatorParameterType.Float, DefaultFloat = 0.5f },
                new AnimatorParameterData { Name = "Turn", Type = AnimatorParameterType.Float, DefaultFloat = -0.25f },
                new AnimatorParameterData { Name = "Count", Type = AnimatorParameterType.Int, DefaultInt = 2 },
            ],
            States =
            [
                new AnimatorStateData { FileId = Idle, Name = "Idle", Motion = IdleClip, Position = new GraphPosition(300, 0) },
                new AnimatorStateData { FileId = Move, Name = "Move", Motion = Local(Outer), Position = new GraphPosition(300, 100) },
            ],
            DefaultState = Idle,
            BlendTrees =
            [
                new BlendTreeData
                {
                    FileId = Outer,
                    Name = "Move Tree",
                    ParameterX = "Speed",
                    ParameterY = "Speed",
                    AutomaticThresholds = false,
                    Children =
                    [
                        new BlendTreeChildData { Motion = IdleClip },
                        new BlendTreeChildData { Motion = Local(Inner), Threshold = 0.5f },
                        new BlendTreeChildData { Motion = WalkClip, Threshold = 1, Speed = -2 },
                    ],
                },
                new BlendTreeData
                {
                    FileId = Inner,
                    Name = "Turn Tree",
                    Type = BlendTreeType.FreeformCartesian2D,
                    ParameterX = "Speed",
                    ParameterY = "Turn",
                    MinThreshold = -1,
                    MaxThreshold = 3,
                    Children =
                    [
                        new BlendTreeChildData { Motion = WalkClip, Threshold = -1, Speed = 1.5f },
                        new BlendTreeChildData { Threshold = 3, Position = new GraphPosition(1, -0.5f) },
                    ],
                },
            ],
        };
    }

    /// <summary>木を count 個にする。状態 Move は 0 番の木を指し、番号 i の木の子は children(i) の木。</summary>
    public static AnimatorControllerData Linked(int count, Func<int, IEnumerable<int>> children)
    {
        return Data() with
        {
            BlendTrees =
            [
                .. Enumerable.Range(0, count).Select(i => new BlendTreeData
                {
                    FileId = Outer + i,
                    Name = $"Tree {i}",
                    ParameterX = "Speed",
                    ParameterY = "Speed",
                    Children = [.. children(i).Select(child => new BlendTreeChildData { Motion = Local(Outer + child) })],
                }),
            ],
        };
    }

    /// <summary>どの木も、自分と親を含む全部の木を指す。</summary>
    public static AnimatorControllerData Cyclic() => Linked(5, _ => Enumerable.Range(0, 5));

    /// <summary>どの木も、次の木を 2 回指す。全部をたどると、箱が 2 の 16 乗になる。</summary>
    public static AnimatorControllerData Doubling() => Linked(16, i => i < 15 ? [i + 1, i + 1] : []);

    public static AnimatorMotionReference Local(long fileId) => new(fileId, string.Empty, 0);

    /// <summary>状態 Move の Motion が <paramref name="tree"/> だけの Controller。</summary>
    public static AnimatorControllerData With(BlendTreeData tree)
    {
        var data = Data();
        return data with
        {
            States = [data.States[1] with { Motion = Local(tree.FileId) }],
            DefaultState = Move,
            BlendTrees = [tree],
        };
    }

    /// <summary>子がクリップだけの木。</summary>
    public static BlendTreeData Tree(bool automatic, params float[] thresholds)
    {
        return new BlendTreeData
        {
            FileId = Outer,
            Name = "Tree",
            ParameterX = "Speed",
            ParameterY = "Speed",
            AutomaticThresholds = automatic,
            MinThreshold = thresholds.Length == 0 ? 0 : thresholds.Min(),
            MaxThreshold = thresholds.Length == 0 ? 1 : thresholds.Max(),
            // Speed で、並べ替えのあとの子を見分ける。
            Children = [.. thresholds.Select((value, i) => new BlendTreeChildData { Motion = IdleClip, Threshold = value, Speed = i + 1 })],
        };
    }
}

public sealed class BlendTreeSerializerTests
{
    private const string ControllerLine = "--- !u!91 &9100000\n";

    [Fact]
    public void Sample_MatchesTheFile()
    {
        var file = RepoFile.Read(Path.Combine("Tests", "Data", "AnimatorController", "blend_tree_sample.controller"));
        Assert.Equal(file, AnimatorControllerSerializer.Write(BlendTreeSamples.Sample()));
        Assert.Equal(file, AnimatorControllerSerializer.Write(Read(file)));
    }

    [Fact]
    public void RoundTrip_KeepsEveryValue()
    {
        var read = Read(SampleText()).Data;
        Assert.Equal([BlendTreeSamples.Outer, BlendTreeSamples.Inner], read.BlendTrees.Select(tree => tree.FileId));
        Assert.Equal(Values(BlendTreeSamples.Data()), Values(read));

        static IEnumerable<string> Values(AnimatorControllerData data)
        {
            return data.BlendTrees.SelectMany(tree => tree.Children
                .Select(child => $"{child.Motion} {child.Threshold:R} {child.Position} {child.Speed:R}")
                .Prepend($"{tree.Name} {tree.Type} {tree.ParameterX} {tree.ParameterY} {tree.AutomaticThresholds} {tree.MinThreshold:R} {tree.MaxThreshold:R}"));
        }
    }

    [Fact]
    public void UnknownFields_StayWithTheirChild()
    {
        // 木 501 の 1 つ目と 3 つ目の子。
        var text = SampleText()
            .Replace("    m_TimeScale: -2\n", "    m_TimeScale: -2\n    m_FutureField: last\n", StringComparison.Ordinal);
        var first = text.IndexOf("    m_Mirror: 0\n", StringComparison.Ordinal);
        text = text.Remove(first, "    m_Mirror: 0\n".Length).Insert(first, "    m_Mirror: 1\n    m_FutureField: first\n");
        var document = Read(text);
        document.Apply(BlendTreeEdit.MoveChild(document.Data, BlendTreeSamples.Outer, 0, 2), 1);
        document.Apply(BlendTreeEdit.MoveChild(document.Data, BlendTreeSamples.Outer, 1, 0), 1);

        var written = AnimatorControllerSerializer.Write(document);
        var items = written[written.IndexOf("--- !u!206 &501\n", StringComparison.Ordinal)..written.IndexOf("--- !u!206 &502\n", StringComparison.Ordinal)]
            .Split("  - serializedVersion: 2\n");
        Assert.Contains("m_TimeScale: -2\n    m_FutureField: last\n", items[1], StringComparison.Ordinal);
        Assert.Contains("m_Mirror: 0\n", items[1], StringComparison.Ordinal);
        Assert.Contains("m_Mirror: 1\n    m_FutureField: first\n", items[3], StringComparison.Ordinal);
        Assert.DoesNotContain("m_FutureField", items[2], StringComparison.Ordinal);
    }

    [Fact]
    public void UnreachableTree_IsKept()
    {
        var unreachable = Document(503, Child("{fileID: 0}", "7"));
        var sample = SampleText();
        var text = sample.Insert(sample.IndexOf(ControllerLine, StringComparison.Ordinal), unreachable);
        var document = Read(text);
        Assert.Equal([BlendTreeSamples.Outer, BlendTreeSamples.Inner], document.Data.BlendTrees.Select(tree => tree.FileId));
        Assert.Equal(text, AnimatorControllerSerializer.Write(document));
    }

    // 値は、C++ の「broken values are errors」と同じ。
    [Theory]
    [InlineData(501, "", "5")]
    [InlineData(501, "speed", "0")]
    [InlineData(501, "threshold", "0")]
    [InlineData(501, "list", "0")]
    [InlineData(501, "guid", "0")]
    [InlineData(501, "position", "0")]
    [InlineData(501, "position x", "0")]
    [InlineData(502, "nested", "4")]
    [InlineData(503, "nested twice", "4")]
    public void BrokenTrees_AreRejected(long brokenTree, string broken, string type)
    {
        const string Clip = "{fileID: 0, guid: 68bb6de3db5149dc809d45131de36360, type: 3}";
        var trees = broken switch
        {
            "speed" => Document(501, Child(Clip, speed: "abc"), type),
            "threshold" => Document(501, Child(Clip, "abc"), type),
            "list" => Document(501, null, type),
            "guid" => Document(501, Child("{fileID: 0, guid: xyz, type: 3}"), type),
            "position" => Document(501, Child(Clip, position: "3"), type),
            "position x" => Document(501, Child(Clip, position: "{x: abc, y: 0}"), type),
            "nested" => Document(501, Child("{fileID: 502}"), type) + Document(502, Child(Clip, speed: "abc")),
            "nested twice" => Document(501, Child(Clip) + Child("{fileID: 502}", "1")) + Document(502, Child("{fileID: 503}"), type)
                + Document(503, Child(Clip, speed: "abc")),
            _ => Document(501, string.Empty, type),
        };
        var sample = SampleText();
        var text = sample[..sample.IndexOf("--- !u!206 &501\n", StringComparison.Ordinal)] + trees
            + sample[sample.IndexOf(ControllerLine, StringComparison.Ordinal)..];

        var exception = Assert.Throws<AnimatorControllerException>(() => Read(text));

        var head = text[..text.IndexOf($"--- !u!206 &{brokenTree}\n", StringComparison.Ordinal)];
        Assert.Equal(head.Count(character => character == '\n') + 1, exception.Line);
    }

    [Fact]
    public void SelfReference_IsReadAndWritten()
    {
        var text = SampleText().Replace("m_Motion: {fileID: 502}", "m_Motion: {fileID: 501}", StringComparison.Ordinal);
        var document = Read(text);
        Assert.Equal(BlendTreeSamples.Outer, Assert.Single(document.Data.BlendTrees).FileId);
        Assert.Equal(text, AnimatorControllerSerializer.Write(document));
    }

    private static string SampleText()
    {
        return AnimatorControllerSerializer.Write(BlendTreeSamples.Sample());
    }

    private static AnimatorControllerDocument Read(string yaml)
    {
        return AnimatorControllerSerializer.Read(yaml, "blend_tree_sample.controller");
    }

    private static string Child(string motion, string threshold = "0", string position = "{x: 0, y: 0}", string speed = "1")
    {
        return $"  - serializedVersion: 2\n    m_Motion: {motion}\n    m_Threshold: {threshold}\n    m_Position: {position}\n    m_TimeScale: {speed}\n";
    }

    /// <param name="children">null なら、並びでない値にする。</param>
    private static string Document(long fileId, string? children, string type = "0")
    {
        var list = children switch { null => " 3\n", "" => " []\n", _ => "\n" + children };
        return $"--- !u!206 &{fileId}\nBlendTree:\n  m_Name: Broken\n  m_Childs:{list}  m_BlendParameter: Speed\n  m_BlendParameterY: Speed\n  m_BlendType: {type}\n";
    }
}
