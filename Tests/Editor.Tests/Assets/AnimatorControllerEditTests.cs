using SDEngine.Editor.Core.Assets;
using Xunit;

namespace SDEngine.Editor.Tests;

/// <summary>1 つの編集。CLI の引数（<c>animator</c> とアセットのパスを省いた形）と、同じ結果になる関数の呼び出し。</summary>
internal sealed record AnimatorEditCase(
    string[] Arguments,
    Func<AnimatorControllerData, AnimatorControllerData> Edit,
    Func<AnimatorControllerData, AnimatorControllerData> Expected);

// 関数のテストと CLI のテストで、同じ操作の表を使う。期待値は、関数を使わずに書く。
internal static class AnimatorEditCases
{
    private const long NewId = 901;
    private static readonly AnimatorMotionReference s_idle = new(0, AnimatorControllerSamples.IdleGuid, 3);
    private static readonly AnimatorMotionReference s_walk = new(0, AnimatorControllerSamples.WalkGuid, 3);
    private static readonly TransitionOwner s_fromIdle = TransitionOwner.State(101);

    public static readonly Dictionary<string, AnimatorEditCase> All = Create().ToDictionary(c => string.Join(' ', c.Arguments));

    private static IEnumerable<AnimatorEditCase> Create()
    {
        var integer = new AnimatorParameterData { Name = "New", Type = AnimatorParameterType.Int, DefaultInt = 7 };
        yield return new(["add-parameter", "New", "Int", "--default", "7"],
            d => AnimatorControllerEdit.AddParameter(d, integer), d => d with { Parameters = [.. d.Parameters, integer] });
        yield return new(["remove-parameter", "Grounded"],
            d => AnimatorControllerEdit.RemoveParameter(d, "Grounded"),
            d => d with { Parameters = [d.Parameters[0], d.Parameters[1], d.Parameters[3]] });
        yield return Parameter("Speed", "0.75", 0, p => p with { DefaultFloat = 0.75f });
        yield return Parameter("Count", "-4", 1, p => p with { DefaultInt = -4 });
        yield return Parameter("Grounded", "false", 2, p => p with { DefaultBool = false });
        yield return Parameter("Jump", "true", 3, p => p with { DefaultBool = true });

        var moving = new AnimatorStateData { FileId = NewId, Name = "New", Motion = s_idle, Position = new(300, 300) };
        yield return new(["add-state", "New", "--motion", "Assets/Motions/Idle/idle_loop.vrma"],
            d => AnimatorControllerEdit.AddState(d, moving), d => d with { States = [.. d.States, moving] });
        var placed = new AnimatorStateData { FileId = NewId, Name = "New", Position = new(40, -20) };
        yield return new(["add-state", "New", "--x", "40", "--y", "-20"],
            d => AnimatorControllerEdit.AddState(d, placed), d => d with { States = [.. d.States, placed] });
        yield return new(["remove-state", "Walk Fast"],
            d => AnimatorControllerEdit.RemoveState(d, 102),
            d => d with { States = [d.States[0] with { Transitions = [] }, d.States[2]], EntryTransitions = [], DefaultState = 101 });
        yield return new(["remove-state", "Empty"],
            d => AnimatorControllerEdit.RemoveState(d, 103),
            d => d with { States = [d.States[0], d.States[1]], AnyStateTransitions = [] });

        yield return State("Idle", "name", "Rest", 0, s => s with { Name = "Rest" });
        yield return State("Idle", "motion", "Assets/Motions/Walk/walk_normal_002.vrma", 0, s => s with { Motion = s_walk });
        yield return State("Idle", "speed", "2.5", 0, s => s with { Speed = 2.5f });
        yield return State("Idle", "speedParameter", "Speed", 0, s => s with { SpeedParameter = "Speed" });
        yield return State("Idle", "loop", "false", 0, s => s with { Loop = false });
        yield return State("Idle", "x", "-20", 0, s => s with { Position = new(-20, 0) });
        yield return State("Idle", "y", "40", 0, s => s with { Position = new(300, 40) });
        yield return State("Walk Fast", "motion", "", 1, s => s with { Motion = null });
        yield return State("Walk Fast", "speedParameter", "", 1, s => s with { SpeedParameter = null });
        yield return new(["set-default-state", "Empty"],
            d => AnimatorControllerEdit.SetDefaultState(d, 103), d => d with { DefaultState = 103 });

        yield return new(["add-transition", "--from", "Idle", "--destination", "Empty"],
            d => AnimatorControllerEdit.AddTransition(d, s_fromIdle, NewId, 103), d => AddFromIdle(d, 103));
        yield return new(["add-transition", "--from", "Idle", "--exit"],
            d => AnimatorControllerEdit.AddTransition(d, s_fromIdle, NewId, null), d => AddFromIdle(d, null));
        yield return new(["add-transition", "--any", "--destination", "Idle"],
            d => AnimatorControllerEdit.AddTransition(d, TransitionOwner.AnyState, NewId, 101),
            d => d with
            {
                AnyStateTransitions =
                [
                    .. d.AnyStateTransitions,
                    new AnimatorTransitionData { FileId = NewId, Destination = 101, HasExitTime = false, CanTransitionToSelf = true },
                ],
            });
        yield return new(["add-transition", "--entry", "--destination", "Empty"],
            d => AnimatorControllerEdit.AddTransition(d, TransitionOwner.Entry, NewId, 103),
            d => d with { EntryTransitions = [.. d.EntryTransitions, new AnimatorEntryTransitionData(NewId, 103, [])] });

        yield return new(["remove-transition", "0", "--from", "Idle"],
            d => AnimatorControllerEdit.RemoveTransition(d, s_fromIdle, 0), d => WithState(d, 0, s => s with { Transitions = [] }));
        yield return new(["remove-transition", "0", "--any"],
            d => AnimatorControllerEdit.RemoveTransition(d, TransitionOwner.AnyState, 0), d => d with { AnyStateTransitions = [] });
        yield return new(["remove-transition", "0", "--entry"],
            d => AnimatorControllerEdit.RemoveTransition(d, TransitionOwner.Entry, 0), d => d with { EntryTransitions = [] });

        yield return Transition("hasExitTime", "true", t => t with { HasExitTime = true });
        yield return Transition("exitTime", "0.9", t => t with { ExitTime = 0.9f });
        yield return Transition("fixedDuration", "true", t => t with { HasFixedDuration = true });
        yield return Transition("duration", "1.5", t => t with { Duration = 1.5f });
        yield return Transition("offset", "0.1", t => t with { Offset = 0.1f });
        yield return Transition("interruptionSource", "NextState", t => t with { InterruptionSource = TransitionInterruptionSource.NextState });
        yield return Transition("orderedInterruption", "true", t => t with { OrderedInterruption = true });
        yield return new(["set-transition", "0", "canTransitionToSelf", "true", "--any"],
            d => AnimatorControllerEdit.SetTransition(d, TransitionOwner.AnyState, 0, t => t with { CanTransitionToSelf = true }),
            d => WithAny(d, t => t with { CanTransitionToSelf = true }));

        yield return new(["set-transition", "0", "destination", "Empty", "--from", "Idle"],
            d => AnimatorControllerEdit.SetDestination(d, s_fromIdle, 0, 103), d => WithFromIdle(d, t => t with { Destination = 103 }));
        yield return new(["set-transition", "0", "destination", "Idle", "--any"],
            d => AnimatorControllerEdit.SetDestination(d, TransitionOwner.AnyState, 0, 101), d => WithAny(d, t => t with { Destination = 101 }));
        yield return new(["set-transition", "0", "destination", "Empty", "--entry"],
            d => AnimatorControllerEdit.SetDestination(d, TransitionOwner.Entry, 0, 103), d => WithEntry(d, t => t with { Destination = 103 }));
        yield return new(["set-transition", "0", "destination", "", "--from", "Idle"],
            d => AnimatorControllerEdit.SetDestination(d, s_fromIdle, 0, null), d => WithFromIdle(d, t => t with { Destination = null }));
        yield return new(["set-transition", "0", "destination", "", "--any"],
            d => AnimatorControllerEdit.SetDestination(d, TransitionOwner.AnyState, 0, null), d => WithAny(d, t => t with { Destination = null }));

        var grounded = new AnimatorConditionData("Grounded", AnimatorConditionMode.IfNot, 0);
        yield return new(["add-condition", "0", "Grounded", "IfNot", "--from", "Idle"],
            d => AnimatorControllerEdit.AddCondition(d, s_fromIdle, 0, grounded),
            d => WithFromIdle(d, t => t with { Conditions = [.. t.Conditions, grounded] }));
        var count = new AnimatorConditionData("Count", AnimatorConditionMode.Greater, 5);
        yield return new(["add-condition", "0", "Count", "Greater", "--any", "--threshold", "5"],
            d => AnimatorControllerEdit.AddCondition(d, TransitionOwner.AnyState, 0, count),
            d => WithAny(d, t => t with { Conditions = [.. t.Conditions, count] }));
        var speed = new AnimatorConditionData("Speed", AnimatorConditionMode.Less, 1.5f);
        yield return new(["add-condition", "0", "Speed", "Less", "--entry", "--threshold", "1.5"],
            d => AnimatorControllerEdit.AddCondition(d, TransitionOwner.Entry, 0, speed),
            d => WithEntry(d, t => t with { Conditions = [.. t.Conditions, speed] }));

        yield return new(["remove-condition", "0", "0", "--from", "Idle"],
            d => AnimatorControllerEdit.RemoveCondition(d, s_fromIdle, 0, 0),
            d => WithFromIdle(d, t => t with { Conditions = [t.Conditions[1]] }));
        yield return new(["remove-condition", "0", "0", "--any"],
            d => AnimatorControllerEdit.RemoveCondition(d, TransitionOwner.AnyState, 0, 0), d => WithAny(d, t => t with { Conditions = [] }));
        yield return new(["remove-condition", "0", "0", "--entry"],
            d => AnimatorControllerEdit.RemoveCondition(d, TransitionOwner.Entry, 0, 0), d => WithEntry(d, t => t with { Conditions = [] }));
    }

    private static AnimatorEditCase Parameter(string name, string value, int index, Func<AnimatorParameterData, AnimatorParameterData> change)
    {
        return new(["set-parameter", name, value],
            d => AnimatorControllerEdit.SetParameter(d, name, change),
            d => d with { Parameters = Replace(d.Parameters, index, change) });
    }

    private static AnimatorEditCase State(
        string name, string field, string value, int index, Func<AnimatorStateData, AnimatorStateData> change)
    {
        return new(["set-state", name, field, value],
            d => AnimatorControllerEdit.SetState(d, 101 + index, change), d => WithState(d, index, change));
    }

    private static AnimatorEditCase Transition(string field, string value, Func<AnimatorTransitionData, AnimatorTransitionData> change)
    {
        return new(["set-transition", "0", field, value, "--from", "Idle"],
            d => AnimatorControllerEdit.SetTransition(d, s_fromIdle, 0, change), d => WithFromIdle(d, change));
    }

    private static AnimatorControllerData AddFromIdle(AnimatorControllerData data, long? destination)
    {
        var added = new AnimatorTransitionData
        {
            FileId = NewId,
            Destination = destination,
            HasExitTime = true,
            ExitTime = 0.75f,
            HasFixedDuration = true,
            Duration = 0.25f,
            Offset = 0,
            InterruptionSource = TransitionInterruptionSource.None,
            OrderedInterruption = true,
            CanTransitionToSelf = true,
        };
        return WithState(data, 0, s => s with { Transitions = [.. s.Transitions, added] });
    }

    private static AnimatorControllerData WithState(
        AnimatorControllerData data, int index, Func<AnimatorStateData, AnimatorStateData> change)
    {
        return data with { States = Replace(data.States, index, change) };
    }

    private static AnimatorControllerData WithFromIdle(
        AnimatorControllerData data, Func<AnimatorTransitionData, AnimatorTransitionData> change)
    {
        return WithState(data, 0, s => s with { Transitions = Replace(s.Transitions, 0, change) });
    }

    private static AnimatorControllerData WithAny(
        AnimatorControllerData data, Func<AnimatorTransitionData, AnimatorTransitionData> change)
    {
        return data with { AnyStateTransitions = Replace(data.AnyStateTransitions, 0, change) };
    }

    private static AnimatorControllerData WithEntry(
        AnimatorControllerData data, Func<AnimatorEntryTransitionData, AnimatorEntryTransitionData> change)
    {
        return data with { EntryTransitions = Replace(data.EntryTransitions, 0, change) };
    }

    private static T[] Replace<T>(IReadOnlyList<T> list, int index, Func<T, T> change)
    {
        var copy = list.ToArray();
        copy[index] = change(copy[index]);
        return copy;
    }
}

public sealed class AnimatorControllerEditTests
{
    private static readonly TransitionOwner s_fromIdle = TransitionOwner.State(101);

    private static readonly (Func<AnimatorControllerData, object> Edit, string Message)[] s_refusals =
    [
        (d => AnimatorControllerEdit.AddParameter(d, new AnimatorParameterData()), "パラメータの名前が空"),
        (d => AnimatorControllerEdit.AddParameter(d, new AnimatorParameterData { Name = "Speed" }), "同じ名前のパラメータがある: Speed"),
        (d => AnimatorControllerEdit.AddParameter(d, new AnimatorParameterData { Name = "New", Type = (AnimatorParameterType)2 }),
            "パラメータの種類が無い: 2"),
        (d => AnimatorControllerEdit.AddParameter(d, new AnimatorParameterData { Name = "New", DefaultFloat = float.NaN }),
            "初めの値が有限の数でない"),
        (d => SetParameter(d, p => p with { DefaultFloat = float.PositiveInfinity }), "初めの値が有限の数でない"),
        (d => AnimatorControllerEdit.RemoveParameter(d, "None"), "パラメータが無い: None"),
        (d => AnimatorControllerEdit.SetParameter(d, "None", p => p), "パラメータが無い: None"),
        (d => AnimatorControllerEdit.FindParameter(d, "None"), "パラメータが無い: None"),
        (d => AddCondition(d, "None", AnimatorConditionMode.If, 0), "パラメータが無い: None"),
        (d => AnimatorControllerEdit.RemoveParameter(d, "Speed"),
            "パラメータ Speed は使われている: Idle の遷移 0 の条件 0、Walk Fast の Speed"),
        (d => AnimatorControllerEdit.RemoveParameter(d, "Count"),
            "パラメータ Count は使われている: Idle の遷移 0 の条件 1、Entry の遷移 0 の条件 0"),
        (d => AnimatorControllerEdit.RemoveParameter(d, "Jump"), "パラメータ Jump は使われている: Any State の遷移 0 の条件 0"),
        (d => SetParameter(d, p => p with { Name = "Other" }), "変えられない項目: Name"),
        (d => SetParameter(d, p => p with { Type = AnimatorParameterType.Int }), "変えられない項目: Type"),
        (d => SetParameter(d, p => p with { DefaultInt = 1 }), "変えられない項目: DefaultInt"),

        (d => AnimatorControllerEdit.AddState(d, NewState() with { Name = "" }), "状態の名前が空"),
        (d => SetIdle(d, s => s with { Name = "" }), "状態の名前が空"),
        (d => AnimatorControllerEdit.AddState(d, NewState() with { Name = "Idle" }), "同じ名前の状態がある: Idle"),
        (d => AnimatorControllerEdit.SetState(d, 103, s => s with { Name = "Idle" }), "同じ名前の状態がある: Idle"),
        (d => AnimatorControllerEdit.AddState(d, NewState() with { Speed = float.NaN }), "Speed が有限の数でない"),
        (d => SetIdle(d, s => s with { Speed = float.NaN }), "Speed が有限の数でない"),
        (d => AnimatorControllerEdit.AddState(d, NewState() with { Position = new(float.NaN, 0) }), "位置が有限の数でない"),
        (d => SetIdle(d, s => s with { Position = new(300, float.NegativeInfinity) }), "位置が有限の数でない"),
        (d => AnimatorControllerEdit.AddState(d, NewState() with { SpeedParameter = "None" }), "Speed に掛けるパラメータが無い: None"),
        (d => SetIdle(d, s => s with { SpeedParameter = "None" }), "Speed に掛けるパラメータが無い: None"),
        (d => AnimatorControllerEdit.AddState(d, NewState() with { SpeedParameter = "Grounded" }),
            "Speed に掛けるパラメータが Float でない: Grounded"),
        (d => SetIdle(d, s => s with { SpeedParameter = "Grounded" }), "Speed に掛けるパラメータが Float でない: Grounded"),
        (d => SetIdle(d, s => s with { FileId = 1 }), "変えられない項目: FileId"),
        (d => SetIdle(d, s => s with { Transitions = [] }), "変えられない項目: Transitions"),
        (d => AnimatorControllerEdit.FindState(d, "None"), "状態が無い: None"),
        (d => AnimatorControllerEdit.RemoveState(d, 999), "状態が無い: 999"),
        (d => AnimatorControllerEdit.SetState(d, 999, s => s), "状態が無い: 999"),
        (d => AnimatorControllerEdit.SetDefaultState(d, 999), "状態が無い: 999"),
        (d => AnimatorControllerEdit.AddTransition(d, TransitionOwner.State(999), 901, 101), "状態が無い: 999"),
        (d => AnimatorControllerEdit.AddTransition(d, s_fromIdle, 901, 999), "状態が無い: 999"),
        (d => AnimatorControllerEdit.SetDestination(d, s_fromIdle, 0, 999), "状態が無い: 999"),

        (d => AnimatorControllerEdit.AddTransition(d, TransitionOwner.Entry, 901, null), "Entry の遷移は Exit へ行けない"),
        (d => AnimatorControllerEdit.SetDestination(d, TransitionOwner.Entry, 0, null), "Entry の遷移は Exit へ行けない"),
        (d => AnimatorControllerEdit.SetTransition(d, TransitionOwner.Entry, 0, t => t), "Entry の遷移は、行き先と条件だけを持つ"),
        (d => AnimatorControllerEdit.RemoveTransition(d, s_fromIdle, 9), "遷移の番号が無い: 9（Idle の遷移は 1 個）"),
        (d => AnimatorControllerEdit.SetTransition(d, s_fromIdle, 9, t => t), "遷移の番号が無い: 9（Idle の遷移は 1 個）"),
        (d => AnimatorControllerEdit.RemoveTransition(d, TransitionOwner.AnyState, -1), "遷移の番号が無い: -1（Any State の遷移は 1 個）"),
        (d => AnimatorControllerEdit.RemoveCondition(d, s_fromIdle, 0, 9), "条件の番号が無い: 9（Idle の遷移 0 の条件は 2 個）"),
        (d => SetFromIdle(d, t => t with { ExitTime = float.NaN }), "ExitTime が有限の数でない"),
        (d => SetFromIdle(d, t => t with { Duration = float.NaN }), "Duration が有限の数でない"),
        (d => SetFromIdle(d, t => t with { Offset = float.NaN }), "Offset が有限の数でない"),
        (d => SetFromIdle(d, t => t with { ExitTime = -0.1f }), "ExitTime は 0 以上にする: -0.1"),
        (d => SetFromIdle(d, t => t with { Duration = -0.1f }), "Duration は 0 以上にする: -0.1"),
        (d => SetFromIdle(d, t => t with { Offset = -0.1f }), "Offset は 0 以上にする: -0.1"),
        (d => SetFromIdle(d, t => t with { InterruptionSource = (TransitionInterruptionSource)9 }), "Interruption Source が無い: 9"),
        (d => SetFromIdle(d, t => t with { CanTransitionToSelf = false }), "Can Transition To Self は、Any State の遷移だけで変えられる"),
        (d => SetFromIdle(d, t => t with { FileId = 1 }), "変えられない項目: FileId"),
        (d => SetFromIdle(d, t => t with { Destination = 103 }), "変えられない項目: Destination"),
        (d => SetFromIdle(d, t => t with { Conditions = [] }), "変えられない項目: Conditions"),
        (d => AddCondition(d, "Speed", AnimatorConditionMode.Greater, float.NaN), "しきい値が有限の数でない"),
        (d => AddCondition(d, "Speed", AnimatorConditionMode.Equals, 0), "比べ方 Equals は、Float のパラメータ Speed に使えない"),
    ];

    public static TheoryData<string> EditNames => [.. AnimatorEditCases.All.Keys];

    public static TheoryData<int> RefusalIndices => [.. Enumerable.Range(0, s_refusals.Length)];

    [Theory]
    [MemberData(nameof(EditNames))]
    public void Edit_ReturnsTheExpectedValue(string name)
    {
        var data = AnimatorControllerSamples.Full().Data;
        var before = Write(data);
        var edit = AnimatorEditCases.All[name];

        Assert.Equal(Write(edit.Expected(data)), Write(edit.Edit(data)));
        Assert.Equal(before, Write(data));
    }

    [Theory]
    [MemberData(nameof(RefusalIndices))]
    public void Edit_RefusesWithTheReason(int index)
    {
        var data = AnimatorControllerSamples.Full().Data;
        var before = Write(data);
        var (edit, message) = s_refusals[index];

        Assert.Equal(message, Assert.Throws<AnimatorControllerEditException>(() => edit(data)).Message);
        Assert.Equal(before, Write(data));
    }

    [Fact]
    public void IsModeAllowed_MatchesTheSpec()
    {
        var allowed =
            from type in Enum.GetValues<AnimatorParameterType>()
            from mode in Enum.GetValues<AnimatorConditionMode>()
            where AnimatorControllerEdit.IsModeAllowed(type, mode)
            select (type, mode);

        Assert.Equal(
            [
                (AnimatorParameterType.Float, AnimatorConditionMode.Greater),
                (AnimatorParameterType.Float, AnimatorConditionMode.Less),
                (AnimatorParameterType.Int, AnimatorConditionMode.Greater),
                (AnimatorParameterType.Int, AnimatorConditionMode.Less),
                (AnimatorParameterType.Int, AnimatorConditionMode.Equals),
                (AnimatorParameterType.Int, AnimatorConditionMode.NotEqual),
                (AnimatorParameterType.Bool, AnimatorConditionMode.If),
                (AnimatorParameterType.Bool, AnimatorConditionMode.IfNot),
                (AnimatorParameterType.Trigger, AnimatorConditionMode.If),
            ],
            allowed);
    }

    [Fact]
    public void RemovingEveryState_ClearsTheDefault()
    {
        var data = AnimatorControllerSamples.Full().Data;
        foreach (var (state, expected) in new[] { (102L, 101L), (101L, 103L), (103L, 0L) })
        {
            data = AnimatorControllerEdit.RemoveState(data, state);
            Assert.Equal(expected, data.DefaultState);
        }
        Assert.Empty(data.States);
        Assert.Empty(data.AnyStateTransitions);
        Assert.Empty(data.EntryTransitions);
    }

    [Fact]
    public void SetState_ChecksOnlyTheChangedField()
    {
        var full = AnimatorControllerSamples.Full().Data;
        var broken = full with { States = [full.States[0] with { SpeedParameter = "Missing" }, .. full.States.Skip(1)] };

        var state = SetIdle(broken, s => s with { Loop = false }).States[0];

        Assert.False(state.Loop);
        Assert.Equal("Missing", state.SpeedParameter);
    }

    private static string Write(AnimatorControllerData data)
    {
        return AnimatorControllerSerializer.Write(new AnimatorControllerDocument("editor_sample.controller", data, 401));
    }

    private static AnimatorStateData NewState()
    {
        return new AnimatorStateData { FileId = 901, Name = "New" };
    }

    private static AnimatorControllerData SetParameter(
        AnimatorControllerData data, Func<AnimatorParameterData, AnimatorParameterData> change)
    {
        return AnimatorControllerEdit.SetParameter(data, "Speed", change);
    }

    private static AnimatorControllerData SetIdle(AnimatorControllerData data, Func<AnimatorStateData, AnimatorStateData> change)
    {
        return AnimatorControllerEdit.SetState(data, 101, change);
    }

    private static AnimatorControllerData SetFromIdle(
        AnimatorControllerData data, Func<AnimatorTransitionData, AnimatorTransitionData> change)
    {
        return AnimatorControllerEdit.SetTransition(data, s_fromIdle, 0, change);
    }

    private static AnimatorControllerData AddCondition(
        AnimatorControllerData data, string parameter, AnimatorConditionMode mode, float threshold)
    {
        return AnimatorControllerEdit.AddCondition(data, s_fromIdle, 0, new AnimatorConditionData(parameter, mode, threshold));
    }

    [Fact]
    public void RenameParameter_FixesTheReferences()
    {
        var sample = AnimatorControllerSamples.Full().Data;
        var anyState = sample.AnyStateTransitions[0];
        var entry = sample.EntryTransitions[0];
        var data = sample with
        {
            AnyStateTransitions =
                [anyState with { Conditions = [.. anyState.Conditions, new AnimatorConditionData("Speed", AnimatorConditionMode.Less, 2)] }],
            EntryTransitions =
                [entry with { Conditions = [.. entry.Conditions, new AnimatorConditionData("Speed", AnimatorConditionMode.Greater, 1)] }],
        };

        var renamed = AnimatorControllerEdit.RenameParameter(data, "Speed", "Velocity");

        Assert.Equal(["Velocity", "Count", "Grounded", "Jump"], renamed.Parameters.Select(parameter => parameter.Name));
        Assert.Equal(["Velocity", "Count"], renamed.States[0].Transitions[0].Conditions.Select(condition => condition.Parameter));
        Assert.Equal("Velocity", renamed.States[1].SpeedParameter);
        Assert.Equal(["Jump", "Velocity"], renamed.AnyStateTransitions[0].Conditions.Select(condition => condition.Parameter));
        Assert.Equal(["Count", "Velocity"], renamed.EntryTransitions[0].Conditions.Select(condition => condition.Parameter));
        Assert.Equal(data.Parameters[0] with { Name = "Velocity" }, renamed.Parameters[0]);
        Assert.Equal(
            data.States[0].Transitions[0].Conditions[0] with { Parameter = "Velocity" }, renamed.States[0].Transitions[0].Conditions[0]);

        Assert.Equal("パラメータの名前が空", Refused(() => AnimatorControllerEdit.RenameParameter(data, "Speed", string.Empty)));
        Assert.Equal("同じ名前のパラメータがある: Count", Refused(() => AnimatorControllerEdit.RenameParameter(data, "Speed", "Count")));
        Assert.Equal("パラメータが無い: None", Refused(() => AnimatorControllerEdit.RenameParameter(data, "None", "Other")));
        Assert.Same(data, AnimatorControllerEdit.RenameParameter(data, "Speed", "Speed"));
    }

    [Fact]
    public void SetFixedNodePosition_ChangesOnlyOneNode()
    {
        var data = AnimatorControllerSamples.Full().Data;
        var position = new GraphPosition(-7.5f, 900);

        Assert.Equal(
            data with { EntryPosition = position }, AnimatorControllerEdit.SetFixedNodePosition(data, AnimatorFixedNode.Entry, position));
        Assert.Equal(
            data with { AnyStatePosition = position }, AnimatorControllerEdit.SetFixedNodePosition(data, AnimatorFixedNode.AnyState, position));
        Assert.Equal(
            data with { ExitPosition = position }, AnimatorControllerEdit.SetFixedNodePosition(data, AnimatorFixedNode.Exit, position));
        Assert.Equal(
            "位置が有限の数でない",
            Refused(() => AnimatorControllerEdit.SetFixedNodePosition(data, AnimatorFixedNode.Exit, new GraphPosition(float.NaN, 0))));
    }

    [Fact]
    public void MakeUniqueName_NumbersFromZero()
    {
        Assert.Equal("New State", AnimatorControllerEdit.MakeUniqueName("New State", ["Idle"]));
        Assert.Equal("New State 0", AnimatorControllerEdit.MakeUniqueName("New State", ["New State"]));
        Assert.Equal("New State 1", AnimatorControllerEdit.MakeUniqueName("New State", ["New State", "New State 0"]));
    }

    [Fact]
    public void AllowedModes_AreInTheOrderOfTheField()
    {
        Assert.Equal([AnimatorConditionMode.Greater, AnimatorConditionMode.Less], AnimatorControllerEdit.AllowedModes(AnimatorParameterType.Float));
        Assert.Equal(
            [AnimatorConditionMode.Greater, AnimatorConditionMode.Less, AnimatorConditionMode.Equals, AnimatorConditionMode.NotEqual],
            AnimatorControllerEdit.AllowedModes(AnimatorParameterType.Int));
        Assert.Equal([AnimatorConditionMode.If, AnimatorConditionMode.IfNot], AnimatorControllerEdit.AllowedModes(AnimatorParameterType.Bool));
        Assert.Equal([AnimatorConditionMode.If], AnimatorControllerEdit.AllowedModes(AnimatorParameterType.Trigger));
    }

    // どの持ち主も、遷移を 3 つ、1 つ目の遷移に条件を 3 つ持つ。
    private static AnimatorControllerData ThreeOfEach()
    {
        AnimatorConditionData[] conditions = [Speed(1), Speed(2), Speed(3)];
        return new AnimatorControllerData
        {
            Parameters = [new AnimatorParameterData { Name = "Speed" }],
            States = [new AnimatorStateData { FileId = 101, Name = "Idle", Transitions = ThreeTransitions(10) }],
            AnyStateTransitions = ThreeTransitions(20),
            EntryTransitions =
            [
                new AnimatorEntryTransitionData(30, 101, conditions), new AnimatorEntryTransitionData(31, 101, []),
                new AnimatorEntryTransitionData(32, 101, []),
            ],
        };

        static AnimatorConditionData Speed(float threshold) => new("Speed", AnimatorConditionMode.Greater, threshold);

        AnimatorTransitionData[] ThreeTransitions(long first) =>
        [
            new() { FileId = first, Destination = 101, Conditions = conditions, Duration = 0.5f }, new() { FileId = first + 1 },
            new() { FileId = first + 2 },
        ];
    }

    private static string Describe(long fileId, long? destination, float duration, IEnumerable<AnimatorConditionData> conditions)
    {
        return string.Create(
            System.Globalization.CultureInfo.InvariantCulture,
            $"{fileId}/{destination}/{duration}/{string.Join(',', conditions.Select(condition => condition.Threshold))}");
    }

    private static List<string>[] Lists(AnimatorControllerData data)
    {
        return
        [
            [.. data.States[0].Transitions.Select(t => Describe(t.FileId, t.Destination, t.Duration, t.Conditions))],
            [.. data.AnyStateTransitions.Select(t => Describe(t.FileId, t.Destination, t.Duration, t.Conditions))],
            [.. data.EntryTransitions.Select(t => Describe(t.FileId, t.Destination, 0, t.Conditions))],
        ];
    }

    [Theory]
    [InlineData(0)]
    [InlineData(1)]
    [InlineData(2)]
    public void MoveTransition_AndMoveCondition_KeepTheRest(int kind)
    {
        TransitionOwner[] owners = [s_fromIdle, TransitionOwner.AnyState, TransitionOwner.Entry];
        var owner = owners[kind];
        var data = ThreeOfEach();
        var before = Lists(data);

        foreach (var (from, to, order) in new[] { (0, 2, new[] { 1, 2, 0 }), (2, 0, [2, 0, 1]) })
        {
            var moved = Lists(AnimatorControllerEdit.MoveTransition(data, owner, from, to));
            var conditions = Lists(AnimatorControllerEdit.MoveCondition(data, owner, 0, from, to));
            for (var i = 0; i < before.Length; i++)
            {
                Assert.Equal(i == kind ? order.Select(index => before[i][index]) : before[i], moved[i]);
                var thresholds = string.Join(',', order.Select(index => index + 1));
                Assert.Equal(i == kind ? [before[i][0].Replace("1,2,3", thresholds, StringComparison.Ordinal), .. before[i].Skip(1)] : before[i], conditions[i]);
            }
        }

        foreach (var (from, to) in new[] { (-1, 0), (3, 0), (0, -1), (0, 3) })
        {
            Assert.Throws<AnimatorControllerEditException>(() => AnimatorControllerEdit.MoveTransition(data, owner, from, to));
            Assert.Throws<AnimatorControllerEditException>(() => AnimatorControllerEdit.MoveCondition(data, owner, 0, from, to));
        }
    }

    [Fact]
    public void SetCondition_ChecksOnlyTheChangedField()
    {
        var mismatched = new AnimatorConditionData("Speed", AnimatorConditionMode.Equals, 3);
        var missing = new AnimatorConditionData("Gone", AnimatorConditionMode.Greater, 3);
        var notANumber = new AnimatorConditionData("Speed", AnimatorConditionMode.Greater, float.NaN);
        var data = new AnimatorControllerData
        {
            Parameters = [new AnimatorParameterData { Name = "Speed" }, new AnimatorParameterData { Name = "Ground", Type = AnimatorParameterType.Bool }],
            AnyStateTransitions = [new AnimatorTransitionData { FileId = 1, Conditions = [mismatched, missing, notANumber] }],
        };

        foreach (var (index, value) in new[]
        {
            (0, mismatched with { Threshold = 5 }), (0, mismatched with { Mode = AnimatorConditionMode.Less }),
            (1, missing with { Threshold = 5 }), (2, notANumber with { Mode = AnimatorConditionMode.Less }),
        })
        {
            var conditions = Set(index, value);
            Assert.Equal(value, conditions[index]);
            Assert.Equal(
                data.AnyStateTransitions[0].Conditions.Where((_, i) => i != index), conditions.Where((_, i) => i != index));
        }
        foreach (var (index, value) in new[]
        {
            (0, mismatched with { Mode = AnimatorConditionMode.NotEqual }), (0, mismatched with { Threshold = float.NaN }),
            (0, mismatched with { Parameter = "Ground" }), (1, missing with { Mode = AnimatorConditionMode.Less }),
        })
        {
            Assert.Throws<AnimatorControllerEditException>(() => Set(index, value));
        }

        IReadOnlyList<AnimatorConditionData> Set(int index, AnimatorConditionData value) =>
            AnimatorControllerEdit.SetCondition(data, TransitionOwner.AnyState, 0, index, value).AnyStateTransitions[0].Conditions;
    }

    private static string Refused(Action action)
    {
        return Assert.Throws<AnimatorControllerEditException>(action).Message;
    }
}
