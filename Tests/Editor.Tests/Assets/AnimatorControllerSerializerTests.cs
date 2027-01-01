using SDEngine.Editor.Core.Assets;
using Xunit;

namespace SDEngine.Editor.Tests;

// C++ の AnimatorControllerFileTests と同じ見本（Tests/Data/AnimatorController）を使う。
internal static class AnimatorControllerSamples
{
    public const string IdleGuid = "68bb6de3db5149dc809d45131de36360";
    public const string WalkGuid = "05bb7af621cc49039321ec4a90086952";

    // どの項目も、既定でない値を 1 回は使う。
    public static AnimatorControllerDocument Full()
    {
        return new AnimatorControllerDocument("editor_sample.controller", new AnimatorControllerData
        {
            Parameters =
            [
                new AnimatorParameterData { Name = "Speed", Type = AnimatorParameterType.Float, DefaultFloat = 0.5f },
                new AnimatorParameterData { Name = "Count", Type = AnimatorParameterType.Int, DefaultInt = 2 },
                new AnimatorParameterData { Name = "Grounded", Type = AnimatorParameterType.Bool, DefaultBool = true },
                new AnimatorParameterData { Name = "Jump", Type = AnimatorParameterType.Trigger },
            ],
            States =
            [
                new AnimatorStateData
                {
                    FileId = 101,
                    Name = "Idle",
                    Motion = new AnimatorMotionReference(0, IdleGuid, 3),
                    Position = new GraphPosition(300, 0),
                    Transitions =
                    [
                        new AnimatorTransitionData
                        {
                            FileId = 201,
                            Destination = 102,
                            Conditions =
                            [
                                new AnimatorConditionData("Speed", AnimatorConditionMode.Greater, 0.1f),
                                new AnimatorConditionData("Count", AnimatorConditionMode.NotEqual, 3),
                            ],
                            HasExitTime = false,
                            ExitTime = 0.5f,
                            HasFixedDuration = false,
                            Duration = 0.4f,
                            Offset = 0.25f,
                            InterruptionSource = TransitionInterruptionSource.CurrentStateThenNextState,
                            OrderedInterruption = false,
                        },
                    ],
                },
                new AnimatorStateData
                {
                    FileId = 102,
                    Name = "Walk Fast",
                    Motion = new AnimatorMotionReference(0, WalkGuid, 3),
                    Speed = -1.5f,
                    SpeedParameter = "Speed",
                    Loop = false,
                    Position = new GraphPosition(300, 100),
                    Transitions = [new AnimatorTransitionData { FileId = 202 }],
                },
                new AnimatorStateData { FileId = 103, Name = "Empty", Position = new GraphPosition(300, 200) },
            ],
            AnyStateTransitions =
            [
                new AnimatorTransitionData
                {
                    FileId = 203,
                    Destination = 103,
                    Conditions = [new AnimatorConditionData("Jump", AnimatorConditionMode.If, 0)],
                    HasExitTime = false,
                    CanTransitionToSelf = false,
                },
            ],
            EntryTransitions =
                [new AnimatorEntryTransitionData(301, 102, [new AnimatorConditionData("Count", AnimatorConditionMode.Equals, 3)])],
            DefaultState = 102,
            AnyStatePosition = new GraphPosition(10, 20),
            EntryPosition = new GraphPosition(30, 40),
            ExitPosition = new GraphPosition(500, 60),
        }, 401);
    }

    /// <summary>途中で切れたファイル。状態のドキュメントの中で終わる。</summary>
    public static string Broken()
    {
        var text = AnimatorControllerSerializer.Write(Full());
        return text[..(text.IndexOf("--- !u!1102", StringComparison.Ordinal) + 40)];
    }
}

public sealed class AnimatorControllerSerializerTests
{
    private const long UnityIdle = -6966079590693042408;

    private static string EditorSample()
    {
        return RepoFile.Read(Path.Combine("Tests", "Data", "AnimatorController", "editor_sample.controller"));
    }

    private static string UnitySample()
    {
        return RepoFile.Read(Path.Combine("Tests", "Data", "AnimatorController", "unity_sample.controller"));
    }

    private static AnimatorControllerDocument Read(string yaml)
    {
        return AnimatorControllerSerializer.Read(yaml, "editor_sample.controller");
    }

    private static string Rewrite(string yaml)
    {
        return AnimatorControllerSerializer.Write(Read(yaml));
    }

    /// <summary><paramref name="anchor"/> より後ろの、最初の <paramref name="from"/> を置き換える。</summary>
    private static string Replace(string text, string anchor, string from, string to)
    {
        var start = text.IndexOf(anchor, StringComparison.Ordinal);
        Assert.True(start >= 0, anchor);
        var index = text.IndexOf(from, start, StringComparison.Ordinal);
        Assert.True(index >= 0, from);
        return text[..index] + to + text[(index + from.Length)..];
    }

    private static int LineOf(string text, string line)
    {
        return Array.IndexOf(text.Split('\n'), line) + 1;
    }

    // 並びの要素のそれぞれに、知らない項目を 1 つずつ足した見本。
    private static string SampleWithUnknownFields()
    {
        var text = Replace(EditorSample(), "  - m_Name: Speed\n", "    m_Controller: {fileID: 9100000}\n",
            "    m_Controller: {fileID: 9100000}\n    m_FutureField: 7\n");
        text = Replace(text, "--- !u!1101 &201\n", "    m_EventTreshold: 0.1\n", "    m_EventTreshold: 0.1\n    m_FutureField: 8\n");
        return Replace(text, "    m_State: {fileID: 101}\n", "    m_Position: {x: 300, y: 0, z: 0}\n",
            "    m_Position: {x: 300, y: 0, z: 5}\n    m_FutureField: 9\n");
    }

    [Fact]
    public void EveryField_RoundTripsExactly()
    {
        var written = AnimatorControllerSerializer.Write(AnimatorControllerSamples.Full());

        var document = Read(written);

        Assert.Equal(written, AnimatorControllerSerializer.Write(document));
        Assert.Equal(401, document.StateMachineFileId);
        var (expected, actual) = (AnimatorControllerSamples.Full().Data, document.Data);
        Assert.Equal(expected.Parameters, actual.Parameters.Select(parameter => parameter with { Source = null }));
        Assert.Equal(expected.States.Count, actual.States.Count);
        foreach (var (left, right) in expected.States.Zip(actual.States))
        {
            Assert.Equal(left with { Transitions = [] }, right with { Transitions = [], ChildSource = null });
            AssertTransitions(left.Transitions, right.Transitions);
        }
        AssertTransitions(expected.AnyStateTransitions, actual.AnyStateTransitions);
        var entry = Assert.Single(actual.EntryTransitions);
        Assert.Equal((301, 102), (entry.FileId, entry.Destination));
        AssertConditions(expected.EntryTransitions[0].Conditions, entry.Conditions);
        Assert.Equal(102, actual.DefaultState);
        Assert.Equal(new GraphPosition(10, 20), actual.AnyStatePosition);
        Assert.Equal(new GraphPosition(30, 40), actual.EntryPosition);
        Assert.Equal(new GraphPosition(500, 60), actual.ExitPosition);
    }

    private static void AssertTransitions(IReadOnlyList<AnimatorTransitionData> expected, IReadOnlyList<AnimatorTransitionData> actual)
    {
        Assert.Equal(expected.Count, actual.Count);
        foreach (var (left, right) in expected.Zip(actual))
        {
            Assert.Equal(left with { Conditions = [] }, right with { Conditions = [] });
            AssertConditions(left.Conditions, right.Conditions);
        }
    }

    private static void AssertConditions(IReadOnlyList<AnimatorConditionData> expected, IReadOnlyList<AnimatorConditionData> actual)
    {
        Assert.Equal(expected, actual.Select(condition => condition with { Source = null }));
    }

    [Fact]
    public void EditorSample_MatchesTheSharedFile()
    {
        Assert.Equal(EditorSample(), AnimatorControllerSerializer.Write(AnimatorControllerSamples.Full()));
    }

    [Fact]
    public void UnitySample_IsRead()
    {
        var data = AnimatorControllerSerializer.Read(UnitySample()).Data;

        Assert.Equal(["Speed", "Count", "Grounded", "Jump"], data.Parameters.Select(parameter => parameter.Name));
        Assert.Equal(["Idle", "Walk", "Empty State", "Blend"], data.States.Select(state => state.Name));
        Assert.All(data.States, state => Assert.True(state.Loop));
        Assert.Equal(1.5f, data.States[1].Speed);
        Assert.Equal("Speed", data.States[1].SpeedParameter);
        Assert.Null(data.States[1].Transitions[1].Destination);
        Assert.Equal(7400000, data.States[0].Motion?.FileId);
        Assert.Equal(2, data.States[0].Motion?.Type);
        Assert.Equal(UnityIdle, data.DefaultState);
    }

    [Fact]
    public void UnitySample_KeepsUnknownContent()
    {
        var input = Replace(UnitySample(), "  m_Name: Idle\n", "  m_Name: Idle\n", "  m_Name: Idle\n  m_FutureField: 7\n");

        var first = Rewrite(input);

        Assert.Contains("  m_Name: Idle\n  m_FutureField: 7\n  m_Speed: 1\n  m_Loop: 1\n  m_CycleOffset: 0\n", first, StringComparison.Ordinal);
        Assert.Contains("  m_EvaluateTransitionsOnStart: 1\n", first, StringComparison.Ordinal);
        var start = input.IndexOf("--- !u!206 ", StringComparison.Ordinal);
        var blendTree = input[start..input.IndexOf("--- !u!1101 ", start, StringComparison.Ordinal)];
        Assert.Contains(blendTree, first, StringComparison.Ordinal);
        Assert.Equal(first, Rewrite(first));
    }

    [Fact]
    public void ListElements_KeepUnknownFields()
    {
        Assert.Equal(SampleWithUnknownFields(), Rewrite(SampleWithUnknownFields()));
    }

    [Fact]
    public void EditedLists_KeepUnknownFieldsWithTheirElement()
    {
        var document = Read(SampleWithUnknownFields());
        var original = document.Data;
        var idle = original.States[0];
        var transition = idle.Transitions[0];

        document.Apply(original with
        {
            Parameters =
            [
                original.Parameters[2], original.Parameters[3], original.Parameters[0] with { Name = "Velocity" },
                new AnimatorParameterData { Name = "New" },
            ],
            States =
            [
                original.States[1], original.States[2],
                idle with { Transitions = [transition with { Conditions = [transition.Conditions[1], transition.Conditions[0]] }] },
            ],
        }, 1);
        var edited = AnimatorControllerSerializer.Write(document);
        document.Apply(original, -1);

        Assert.Contains(
            "  - m_Name: Velocity\n    m_Type: 1\n    m_DefaultFloat: 0.5\n    m_DefaultInt: 0\n    m_DefaultBool: 0\n"
            + "    m_Controller: {fileID: 9100000}\n    m_FutureField: 7\n"
            + "  - m_Name: New\n    m_Type: 1\n    m_DefaultFloat: 0\n    m_DefaultInt: 0\n    m_DefaultBool: 0\n"
            + "    m_Controller: {fileID: 9100000}\n  m_AnimatorLayers:\n",
            edited, StringComparison.Ordinal);
        Assert.DoesNotContain("m_Name: Count", edited, StringComparison.Ordinal);
        Assert.Contains(
            "    m_ConditionEvent: Count\n    m_EventTreshold: 3\n  - m_ConditionMode: 3\n    m_ConditionEvent: Speed\n"
            + "    m_EventTreshold: 0.1\n    m_FutureField: 8\n  m_DstStateMachine",
            edited, StringComparison.Ordinal);
        Assert.Contains(
            "    m_State: {fileID: 101}\n    m_Position: {x: 300, y: 0, z: 5}\n    m_FutureField: 9\n  m_ChildStateMachines",
            edited, StringComparison.Ordinal);
        Assert.Equal(SampleWithUnknownFields(), AnimatorControllerSerializer.Write(document));
    }

    [Fact]
    public void RemovedState_IsNotWritten_AndUndoRestoresUnknownFields()
    {
        var document = Read(Replace(UnitySample(), "  m_Name: Idle\n", "  m_Name: Idle\n", "  m_Name: Idle\n  m_FutureField: 7\n"));
        var original = document.Data;

        document.Apply(original with { States = original.States.Skip(1).ToList() }, 1);
        var removed = AnimatorControllerSerializer.Write(document);
        document.Apply(original, -1);

        Assert.DoesNotContain($"&{UnityIdle}\n", removed, StringComparison.Ordinal);
        Assert.DoesNotContain("&-3130950867732327989\n", removed, StringComparison.Ordinal);
        Assert.Contains("  m_FutureField: 7\n", AnimatorControllerSerializer.Write(document), StringComparison.Ordinal);
    }

    [Fact]
    public void DanglingReferences_AreKept()
    {
        var input = Replace(EditorSample(), "--- !u!1107 ", "  m_ChildStates:\n",
            "  m_ChildStates:\n  - serializedVersion: 1\n    m_State: {fileID: 991}\n    m_Position: {x: 1, y: 2, z: 3}\n");
        input = Replace(input, "--- !u!1102 &101\n", "  m_Transitions:\n", "  m_Transitions:\n  - {fileID: 992}\n");
        input = Replace(input, "--- !u!1107 ", "  m_AnyStateTransitions:\n", "  m_AnyStateTransitions:\n  - {fileID: 993}\n");
        input = Replace(input, "--- !u!1107 ", "  m_EntryTransitions:\n", "  m_EntryTransitions:\n  - {fileID: 994}\n");

        var data = Read(input).Data;
        var first = Rewrite(input);

        Assert.Equal(3, data.States.Count);
        Assert.Single(data.States[0].Transitions);
        Assert.Single(data.AnyStateTransitions);
        Assert.Single(data.EntryTransitions);
        Assert.Contains("    m_State: {fileID: 991}\n    m_Position: {x: 1, y: 2, z: 3}\n  m_ChildStateMachines", first, StringComparison.Ordinal);
        Assert.Contains("  - {fileID: 201}\n  - {fileID: 992}\n  m_StateMachineBehaviours", first, StringComparison.Ordinal);
        Assert.Contains("  - {fileID: 203}\n  - {fileID: 993}\n  m_EntryTransitions", first, StringComparison.Ordinal);
        Assert.Contains("  - {fileID: 301}\n  - {fileID: 994}\n  m_StateMachineTransitions", first, StringComparison.Ordinal);
        Assert.Equal(first, Rewrite(first));
    }

    [Fact]
    public void WrongClassReference_IsKept()
    {
        var input = Replace(EditorSample(), "--- !u!1107 ", "  m_EntryTransitions:\n", "  m_EntryTransitions:\n  - {fileID: 201}\n");

        Assert.Single(Read(input).Data.EntryTransitions);
        Assert.Contains("  m_EntryTransitions:\n  - {fileID: 301}\n  - {fileID: 201}\n  m_State", Rewrite(input), StringComparison.Ordinal);
    }

    [Theory]
    [InlineData("--- !u!1102 &101", "  m_Speed: 1\n", "  m_Speed: abc\n")]
    [InlineData("--- !u!1102 101", "--- !u!1102 &101\n", "--- !u!1102 101\n")]
    [InlineData("--- !u!1102 &101", "  m_Name: Idle\n", "  m_Name: [\n")]
    [InlineData("--- !u!1102 &101", null, "- a\n")]
    [InlineData("--- !u!91 &9100000", "    m_DefaultInt: 2\n", "    m_DefaultInt: 1.5\n")]
    [InlineData("--- !u!91 &9100000", "    m_DefaultInt: 2\n", "    m_DefaultInt: 2147483648\n")]
    [InlineData("--- !u!1102 &101", "  m_Loop: 1\n", "  m_Loop: true\n")]
    [InlineData("--- !u!1102 &101", "guid: 68bb6de3db5149dc809d45131de36360", "guid: xyz")]
    [InlineData("--- !u!1102 &101", "  m_Motion: {fileID: 0, ", "  m_Motion: {")]
    [InlineData("--- !u!1107 &401", "  m_ChildStateMachines: []\n", "  m_ChildStateMachines: {a: 1}\n")]
    [InlineData("--- !u!1107 &401", "  m_ChildStateMachines: []\n", "  m_ChildStateMachines: x\n")]
    public void BrokenFile_ThrowsWithLine(string separator, string? from, string to)
    {
        var sample = EditorSample();
        if (from is null)
        {
            var body = sample.IndexOf(separator + "\n", StringComparison.Ordinal) + separator.Length + 1;
            from = sample[body..sample.IndexOf("--- ", body, StringComparison.Ordinal)];
        }
        var anchor = separator.Replace("1102 101", "1102 &101", StringComparison.Ordinal);
        var broken = Replace(sample, anchor, from, to);

        var exception = Assert.Throws<AnimatorControllerException>(() => Read(broken));

        Assert.Equal(LineOf(broken, separator), exception.Line);
        Assert.True(exception.Line > 0);
    }

    [Fact]
    public void NonZeroBool_IsTrue()
    {
        var input = Replace(EditorSample(), "--- !u!1102 &102\n", "  m_Loop: 0\n", "  m_Loop: 2\n");

        Assert.True(Read(input).Data.States[1].Loop);
        Assert.Contains("  m_Speed: -1.5\n  m_Loop: 1\n", Rewrite(input), StringComparison.Ordinal);
    }

    [Fact]
    public void Name_FollowsTheFile()
    {
        var walk = AnimatorControllerSerializer.Write(AnimatorControllerSerializer.Read(UnitySample(), "Walk.controller"));
        var untitled = AnimatorControllerSerializer.Write(new AnimatorControllerDocument());

        Assert.Contains("  m_Name: Walk\n  serializedVersion: 6\n  m_AnimatorParameters:", walk, StringComparison.Ordinal);
        Assert.Contains("  m_Name: Untitled\n  serializedVersion: 6\n  m_AnimatorParameters: []", untitled, StringComparison.Ordinal);
    }

    // 引用符が無いと、- は並びの印に、Null は空の値に読まれる。
    [Theory]
    [InlineData("-")]
    [InlineData("- a")]
    [InlineData("Null")]
    [InlineData("a: \"b\" \\ #c")]
    [InlineData("走る")]
    public void AnyName_RoundTrips(string name)
    {
        var written = AnimatorControllerSerializer.Write(new AnimatorControllerDocument(null, new AnimatorControllerData
        {
            Parameters = [new AnimatorParameterData { Name = name }],
        }));

        Assert.Equal(name, Assert.Single(AnimatorControllerSerializer.Read(written).Data.Parameters).Name);
    }

    [Fact]
    public void FileWithoutLayers_GetsABaseLayerWhenWritten()
    {
        const string Input = "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!91 &9100000\nAnimatorController:\n  m_Name: A\n  m_AnimatorLayers: []\n";
        var document = Read(Input);
        document.Apply(document.Data with { States = [new AnimatorStateData { FileId = document.NewFileId(), Name = "S" }] }, 1);

        Assert.Equal("S", Assert.Single(Read(AnimatorControllerSerializer.Write(document)).Data.States).Name);
    }

    [Fact]
    public void CreateMenu_WritesOneEmptyBaseLayer()
    {
        using var files = new AssetProject();
        var created = new AssetFactory(files.Database, SampleScenes.LoadSchema()).Create(AssetKind.AnimatorController, "Assets");

        Assert.Equal("Assets/New Animator Controller.controller", created.Path);
        var text = files.Read(created.Path);
        var document = Read(text);
        Assert.Empty(document.Data.States);
        Assert.Equal(0, document.Data.DefaultState);
        Assert.Single(text.Split('\n'), line => line.StartsWith("    m_StateMachine: ", StringComparison.Ordinal));
        Assert.Contains("  - serializedVersion: 5\n    m_Name: \"Base Layer\"\n", text, StringComparison.Ordinal);
        Assert.Contains($"    m_StateMachine: {{fileID: {document.StateMachineFileId}}}\n", text, StringComparison.Ordinal);
        Assert.Contains("  m_DefaultState: {fileID: 0}\n", text, StringComparison.Ordinal);
        var meta = MetaFile.Read(files.Read(created.Path + ".meta"));
        Assert.Equal("NativeFormatImporter", meta.ImporterName);
        Assert.Equal(9100000, meta.MainObjectFileId);
    }
}
