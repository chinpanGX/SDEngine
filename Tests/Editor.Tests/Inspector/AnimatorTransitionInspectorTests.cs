using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector.Animator;
using Xunit;
using Mode = SDEngine.Editor.Core.Assets.AnimatorConditionMode;

namespace SDEngine.Editor.Tests.Inspector;

/// <summary>遷移と条件の Inspector の ViewModel。</summary>
public sealed class AnimatorTransitionInspectorTests
{
    private const long Idle = AnimatorInspectorFixture.Idle;
    private const long Walk = AnimatorInspectorFixture.Walk;

    private static readonly TransitionOwner s_fromIdle = AnimatorInspectorFixture.FromIdle;

    private static readonly (TransitionOwner Owner, long First)[] s_owners =
        [(s_fromIdle, 201), (TransitionOwner.AnyState, 301), (TransitionOwner.Entry, 401)];

    private readonly AnimatorInspectorFixture _f = new();

    private static AnimatorTransitionInspectorViewModel Open(AnimatorInspectorFixture f, TransitionOwner? owner = null, long transition = 201)
    {
        return new AnimatorTransitionInspectorViewModel(f.Document, f.Undo, owner ?? s_fromIdle, transition);
    }

    private static AnimatorInspectorFixture WithConditions(params AnimatorConditionData[] conditions)
    {
        return new AnimatorInspectorFixture(AnimatorInspectorFixture.WithConditions(conditions));
    }

    private AnimatorTransitionData First(TransitionOwner owner) => AnimatorControllerEdit.Transitions(_f.Data, owner)[0];

    [Fact]
    public void EveryTransitionField_IsUndoneOnce()
    {
        foreach (var (owner, first) in s_owners)
        {
            using var model = Open(_f, owner, first);
            Assert.Equal((owner.IsEntry, owner.IsAnyState), (model.IsEntry, model.IsAnyState));
            _f.AssertUndoneOnce("Destination", () => model.DestinationIndex = 0);
            if (owner.IsEntry)
            {
                continue;
            }
            _f.AssertUndoneOnce("HasExitTime", () => model.HasExitTime = false);
            _f.AssertUndoneOnce("ExitTime", () => model.ExitTime = 0.5f);
            _f.AssertUndoneOnce("FixedDuration", () => model.HasFixedDuration = false);
            _f.AssertUndoneOnce("Duration", () => model.Duration = 0.5f);
            _f.AssertUndoneOnce("Offset", () => model.Offset = 0.5f);
            _f.AssertUndoneOnce("InterruptionSource", () => model.InterruptionSourceIndex = 2);
            _f.AssertUndoneOnce("OrderedInterruption", () => model.OrderedInterruption = false);
            if (owner.IsAnyState)
            {
                _f.AssertUndoneOnce("CanTransitionToSelf", () => model.CanTransitionToSelf = false);
            }
        }
        using var exit = Open(_f);
        Assert.Equal(["Idle", "Walk", "Exit"], exit.Destinations);
        _f.AssertUndoneOnce("Exit", () => exit.DestinationIndex = 2);
        Assert.Equal("Idle → Walk", exit.Title);
    }

    [Fact]
    public void ConditionOperations_AreUndoneOnce()
    {
        foreach (var (owner, first) in s_owners)
        {
            using var model = Open(_f, owner, first);
            using var list = new AnimatorTransitionListViewModel(_f.Document, _f.Undo, owner, (_, _) => { });
            (string Name, Action Run)[] operations =
            [
                ("Add", model.AddCondition), ("Remove", () => model.Conditions[0].RemoveCommand.Execute(null)),
                ("Down", () => model.Conditions[0].MoveDownCommand.Execute(null)), ("Up", () => model.Conditions[1].MoveUpCommand.Execute(null)),
                ("Parameter", () => model.Conditions[1].ParameterIndex = 2), ("Mode", () => model.Conditions[1].ModeIndex = 1),
                ("Threshold", () => model.Conditions[1].Threshold = 9),
                ("TransitionDown", () => list.Items[0].MoveDownCommand.Execute(null)), ("TransitionUp", () => list.Items[1].MoveUpCommand.Execute(null)),
                ("TransitionRemove", () => list.Items[1].RemoveCommand.Execute(null)),
            ];
            foreach (var (name, run) in operations)
            {
                _f.AssertUndoneOnce($"{first} {name}", () =>
                {
                    var before = _f.Data;
                    run();
                    Assert.Equal(!owner.IsEntry && !owner.IsAnyState, !ReferenceEquals(before.States, _f.Data.States));
                    Assert.Equal(owner.IsAnyState, !ReferenceEquals(before.AnyStateTransitions, _f.Data.AnyStateTransitions));
                    Assert.Equal(owner.IsEntry, !ReferenceEquals(before.EntryTransitions, _f.Data.EntryTransitions));
                });
            }
            Assert.Equal([1f, 2f], _f.ConditionsOf(owner).Select(condition => condition.Threshold));
            model.Conditions[1].MoveUpCommand.Execute(null);
            Assert.Equal([2f, 1f], _f.ConditionsOf(owner).Select(condition => condition.Threshold));
            Assert.Equal([2f, 1f], model.Conditions.Select(row => row.Threshold));
            Assert.Equal([(false, true), (true, false)], model.Conditions.Select(row => (row.CanMoveUp, row.CanMoveDown)));
            _f.Undo.Undo();
        }
    }

    [Fact]
    public void Modes_MatchTheParameterType()
    {
        var f = WithConditions(new("Speed", Mode.Greater, 0), new("Count", Mode.Equals, 0), new("Ground", Mode.IfNot, 0), new("Jump", Mode.If, 0));
        using var model = Open(f);
        Assert.Equal(
            ["Greater,Less", "Greater,Less,Equals,NotEqual", "true,false", "true"], model.Conditions.Select(row => string.Join(',', row.Modes)));
        Assert.Equal([0, 2, 1, 0], model.Conditions.Select(row => row.ModeIndex));
        Assert.Equal([true, true, true, false], model.Conditions.Select(row => row.HasMode));
        Assert.Equal([true, true, false, false], model.Conditions.Select(row => row.HasThreshold));
        Assert.Equal([false, true, false, false], model.Conditions.Select(row => row.IsInteger));
    }

    [Fact]
    public void ChangingTheParameter_FixesTheMode()
    {
        var count = new AnimatorConditionData("Count", Mode.Equals, 3);
        foreach (var (condition, parameter, mode, threshold) in new[]
        {
            (count, "Ground", Mode.If, 3f), (count, "Jump", Mode.If, 3f), (count, "Speed", Mode.Greater, 3f), (count, "Rank", Mode.Greater, 3f),
            (new AnimatorConditionData("Speed", Mode.Less, 3.7f), "Count", Mode.Greater, 3f),
            (new AnimatorConditionData("Speed", Mode.Less, -3.7f), "Count", Mode.Greater, -4f),
        })
        {
            var f = WithConditions(condition);
            using var model = Open(f);
            var row = Assert.Single(model.Conditions);
            f.AssertUndoneOnce(parameter, () =>
            {
                row.ParameterIndex = row.Parameters.ToList().IndexOf(parameter);
                Assert.Equal(new AnimatorConditionData(parameter, mode, threshold), Assert.Single(f.ConditionsOf(s_fromIdle)));
                Assert.Equal(0, row.ModeIndex);
            });
        }
    }

    [Fact]
    public void TransitionWithoutConditionAndExitTime_ShowsTheWarning()
    {
        const string Text = "条件も Exit Time も無いので、この遷移は使われない";
        using var model = Open(_f, transition: 202);
        Assert.Empty(model.Warning);
        model.HasExitTime = false;
        Assert.Equal(Text, model.Warning);
        model.AddCondition();
        Assert.Empty(model.Warning);
        model.Conditions[0].RemoveCommand.Execute(null);
        Assert.Equal(Text, model.Warning);
        model.HasExitTime = true;
        Assert.Empty(model.Warning);
    }

    [Fact]
    public void EntryTransition_HasNoWarning()
    {
        using var model = Open(_f, TransitionOwner.Entry, 402);
        Assert.Equal("Entry → Idle", model.Title);
        Assert.Empty(model.Conditions);
        Assert.Empty(model.Warning);
    }

    [Fact]
    public void AfterMovingATransition_TheSameOneIsEdited()
    {
        _f.Change(data => AnimatorControllerEdit.AddTransition(data, s_fromIdle, 203, Walk));
        using var model = Open(_f, transition: 202);
        using var list = new AnimatorTransitionListViewModel(_f.Document, _f.Undo, s_fromIdle, (_, _) => { });
        list.Items[1].MoveUpCommand.Execute(null);
        model.Duration = 9;
        Assert.Equal(
            [(202L, 9f), (201L, 0.25f), (203L, 0.25f)], _f.Data.States[0].Transitions.Select(transition => (transition.FileId, transition.Duration)));
        Assert.Equal([202L, 201L, 203L], list.Items.Select(item => item.FileId));
    }

    [Fact]
    public void RefusedValues_RestoreTheField()
    {
        foreach (var (name, get, set) in TimeFields())
        {
            using var model = Open(_f);
            var before = get(model);
            var notified = false;
            model.PropertyChanged += (_, e) => notified |= e.PropertyName == name;
            _f.AssertUnchanged(() => set(model, float.NaN));
            Assert.Equal(before, get(model));
            Assert.NotEmpty(model.Message);
            Assert.True(notified, name);
        }
    }

    [Fact]
    public void NegativeTimes_BecomeZero()
    {
        _f.Change(data => AnimatorControllerEdit.SetTransition(
            data, s_fromIdle, 0, transition => transition with { ExitTime = 0.7f, Duration = 0.2f, Offset = 0.3f }));
        using var model = Open(_f);
        foreach (var (name, get, set) in TimeFields())
        {
            foreach (var (input, expected) in new[] { (-0.5f, 0f), (2.5f, 2.5f) })
            {
                _f.AssertUndoneOnce(name, () =>
                {
                    set(model, input);
                    Assert.Equal(expected, get(model));
                    Assert.Empty(model.Message);
                });
            }
        }
        Assert.Equal((0.7f, 0.2f, 0.3f), (First(s_fromIdle).ExitTime, First(s_fromIdle).Duration, First(s_fromIdle).Offset));
    }

    private static (string Name, Func<AnimatorTransitionInspectorViewModel, float> Get, Action<AnimatorTransitionInspectorViewModel, float> Set)[]
        TimeFields()
    {
        return
        [
            (nameof(AnimatorTransitionInspectorViewModel.ExitTime), model => model.ExitTime, (model, value) => model.ExitTime = value),
            (nameof(AnimatorTransitionInspectorViewModel.Duration), model => model.Duration, (model, value) => model.Duration = value),
            (nameof(AnimatorTransitionInspectorViewModel.Offset), model => model.Offset, (model, value) => model.Offset = value),
        ];
    }

    [Fact]
    public void IntegerThreshold_IsTruncated()
    {
        foreach (var (condition, inputs) in new[]
        {
            (new AnimatorConditionData("Count", Mode.Equals, 3), new[] { (1.5f, 1f), (-1.5f, -1f), (2.7f, 2f), (-0.5f, 0f) }),
            (new AnimatorConditionData("Speed", Mode.Greater, 3), [(1.5f, 1.5f), (-1.5f, -1.5f)]),
        })
        {
            var f = WithConditions(condition);
            using var model = Open(f);
            foreach (var (input, expected) in inputs)
            {
                f.AssertUndoneOnce(condition.Parameter, () =>
                {
                    model.Conditions[0].Threshold = input;
                    Assert.Equal(expected, model.Conditions[0].Threshold);
                    var saved = f.ConditionsOf(s_fromIdle)[0].Threshold;
                    Assert.Equal(expected, saved);
                    Assert.False(float.IsNegative(saved) && saved == 0);
                    Assert.Empty(model.Message);
                });
                Assert.Equal(3, model.Conditions[0].Threshold);
            }
        }

        var file = WithConditions(new AnimatorConditionData("Count", Mode.Equals, 1.5f));
        file.AssertUnchanged(() =>
        {
            using var opened = Open(file);
            Assert.Equal(1, opened.Conditions[0].Threshold);
            opened.Conditions[0].Threshold = 1;
        });
        using var edited = Open(file);
        edited.Conditions[0].Threshold = 2;
        Assert.Equal(2, file.ConditionsOf(s_fromIdle)[0].Threshold);
        Assert.Equal(1, file.Undo.UndoCount);
    }

    [Fact]
    public void AddCondition_UsesTheFirstParameter()
    {
        foreach (var (type, mode) in new[]
        {
            (AnimatorParameterType.Float, Mode.Greater), (AnimatorParameterType.Int, Mode.Greater), (AnimatorParameterType.Bool, Mode.If),
            (AnimatorParameterType.Trigger, Mode.If),
        })
        {
            var f = new AnimatorInspectorFixture(AnimatorInspectorFixture.WithConditions() with
            {
                Parameters = [AnimatorInspectorFixture.Parameter("A", type), AnimatorInspectorFixture.Parameter("B", AnimatorParameterType.Int)],
            });
            using var model = Open(f);
            Assert.True(model.CanAddCondition);
            model.AddCondition();
            model.Conditions[0].ParameterIndex = 1;
            model.AddCondition();
            Assert.Equal(new AnimatorConditionData("A", mode, 0), f.ConditionsOf(s_fromIdle)[1]);
        }
        var empty = new AnimatorInspectorFixture(AnimatorInspectorFixture.WithConditions() with { Parameters = [] });
        using var none = Open(empty);
        Assert.False(none.CanAddCondition);
        empty.AssertUnchanged(none.AddCondition);
    }

    [Fact]
    public void AnyStateTransition_DoesNotOfferExit()
    {
        var sample = AnimatorInspectorFixture.Sample();
        var f = new AnimatorInspectorFixture(sample with
        {
            AnyStateTransitions = [sample.AnyStateTransitions[0], sample.AnyStateTransitions[1] with { Destination = null }],
        });
        f.AssertUnchanged(() =>
        {
            using var toState = Open(f, TransitionOwner.AnyState, 301);
            Assert.Equal(["Idle", "Walk"], toState.Destinations);
            using var toExit = Open(f, TransitionOwner.AnyState, 302);
            Assert.Equal(["Idle", "Walk", "Exit"], toExit.Destinations);
            Assert.Equal(2, toExit.DestinationIndex);
        });
    }

    [Fact]
    public void MissingParameter_CanBeReplaced()
    {
        var f = WithConditions(new AnimatorConditionData("Gone", Mode.Equals, 3));
        using var model = Open(f);
        var row = model.Conditions[0];
        Assert.Equal("Gone（無い）", row.Parameters[^1]);
        Assert.Equal(row.Parameters.Count - 1, row.ParameterIndex);
        Assert.False(row.HasMode);
        Assert.False(row.HasThreshold);

        row.ParameterIndex = 0;
        Assert.Equal(new AnimatorConditionData("Speed", Mode.Greater, 3), f.ConditionsOf(s_fromIdle)[0]);
        Assert.DoesNotContain("Gone（無い）", row.Parameters);
        Assert.Equal((0, 0), (row.ParameterIndex, row.ModeIndex));
    }

    [Fact]
    public void ModeOutsideTheType_CanBeEdited()
    {
        var f = WithConditions(new("Speed", Mode.Equals, 3), new("Ground", Mode.Greater, 0));
        using var model = Open(f);
        var (speed, ground) = (model.Conditions[0], model.Conditions[1]);
        f.AssertUnchanged(() =>
        {
            Assert.Equal((-1, -1), (speed.ModeIndex, ground.ModeIndex));
            Assert.Equal((2, 2), (speed.Modes.Count, ground.Modes.Count));
            Assert.Equal((true, false), (speed.HasThreshold, ground.HasThreshold));
            speed.ModeIndex = -1;
            ground.ModeIndex = -1;
        });

        speed.Threshold = 5;
        Assert.Equal(new AnimatorConditionData("Speed", Mode.Equals, 5), f.ConditionsOf(s_fromIdle)[0]);
        Assert.Empty(model.Message);
        Assert.Equal(1, f.Undo.UndoCount);

        f.AssertUnchanged(() => speed.Threshold = float.NaN);
        Assert.Equal(5, speed.Threshold);
        Assert.NotEmpty(model.Message);

        speed.ModeIndex = 1;
        ground.ModeIndex = 0;
        Assert.Equal([new("Speed", Mode.Less, 5), new("Ground", Mode.If, 0)], f.ConditionsOf(s_fromIdle));
        Assert.Equal(3, f.Undo.UndoCount);
    }

    [Fact]
    public void WritesDuringRefresh_AreIgnored()
    {
        using var model = Open(_f);
        Assert.Equal(1, model.DestinationIndex);
        var written = false;
        model.PropertyChanged += (_, e) =>
        {
            if (e.PropertyName == nameof(model.Destinations))
            {
                written = true;
                model.DestinationIndex = 0;
            }
        };
        _f.Change(data => AnimatorControllerEdit.AddState(data, new AnimatorStateData { FileId = 103, Name = "Run" }));
        Assert.True(written);
        Assert.Equal(Walk, First(s_fromIdle).Destination);
        Assert.Equal(1, model.DestinationIndex);
        Assert.Equal(1, _f.Undo.UndoCount);
    }

    [Fact]
    public void InterruptionSources_MatchTheSpec()
    {
        using var model = Open(_f);
        Assert.Equal(
            ["None", "Current State", "Next State", "Current State Then Next State", "Next State Then Current State"], model.InterruptionSources);
        foreach (var source in Enum.GetValues<TransitionInterruptionSource>())
        {
            model.InterruptionSourceIndex = (int)source;
            Assert.Equal(source, First(s_fromIdle).InterruptionSource);
            Assert.Equal((int)source, model.InterruptionSourceIndex);
        }
        _f.AssertUnchanged(() => model.InterruptionSourceIndex = 5);
    }

    [Fact]
    public void Refresh_WithoutTheTarget_DoesNothing()
    {
        using var model = Open(_f);
        _f.Change(data => AnimatorControllerEdit.RemoveTransition(data, s_fromIdle, 0));
        _f.Change(data => AnimatorControllerEdit.SetState(data, Idle, state => state with { Name = "Stand" }));
        Assert.Equal(("Idle → Walk", 0.25f), (model.Title, model.Duration));
        _f.AssertUnchanged(() =>
        {
            model.Duration = 2;
            model.AddCondition();
            model.Conditions[0].Threshold = 8;
        });

        _f.Undo.Undo();
        _f.Undo.Undo();
        _f.Change(data => AnimatorControllerEdit.SetTransition(data, s_fromIdle, 0, transition => transition with { Duration = 3 }));
        Assert.Equal(3, model.Duration);
    }
}
