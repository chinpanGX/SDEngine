using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests.Inspector;

/// <summary>Animator の状態と遷移の Inspector のテストの部品。文書と、Undo の履歴を持つ。</summary>
internal sealed class AnimatorInspectorFixture
{
    public const long Idle = 101;
    public const long Walk = 102;

    public static readonly TransitionOwner FromIdle = TransitionOwner.State(Idle);

    public AnimatorInspectorFixture(AnimatorControllerData? data = null)
    {
        Document = new AnimatorControllerDocument("Hero.controller", data ?? Sample());
    }

    public AnimatorControllerDocument Document { get; }

    public UndoStack Undo { get; } = new();

    public AnimatorControllerData Data => Document.Data;

    public string Text => AnimatorControllerSerializer.Write(Document);

    public static AnimatorConditionData Speed(float threshold) => new("Speed", AnimatorConditionMode.Greater, threshold);

    /// <summary>どの持ち主も、遷移を 2 つ、1 つ目の遷移に条件を 2 つ持つ。</summary>
    public static AnimatorControllerData Sample()
    {
        return new AnimatorControllerData
        {
            Parameters =
            [
                Parameter("Speed", AnimatorParameterType.Float), Parameter("Count", AnimatorParameterType.Int),
                Parameter("Ground", AnimatorParameterType.Bool), Parameter("Jump", AnimatorParameterType.Trigger),
                Parameter("Rank", AnimatorParameterType.Int),
            ],
            States =
            [
                new AnimatorStateData { FileId = Idle, Name = "Idle", Transitions = [Transition(201, Walk), new() { FileId = 202 }] },
                new AnimatorStateData { FileId = Walk, Name = "Walk" },
            ],
            AnyStateTransitions = [Transition(301, Walk), Transition(302, Idle)],
            EntryTransitions =
                [new AnimatorEntryTransitionData(401, Walk, [Speed(1), Speed(2)]), new AnimatorEntryTransitionData(402, Idle, [])],
            DefaultState = Idle,
        };
    }

    public static AnimatorParameterData Parameter(string name, AnimatorParameterType type) => new() { Name = name, Type = type };

    /// <summary>1 つ目の持ち主の条件を差し替えた見本。</summary>
    public static AnimatorControllerData WithConditions(params AnimatorConditionData[] conditions)
    {
        var sample = Sample();
        var idle = sample.States[0];
        return sample with
        {
            States = [idle with { Transitions = [idle.Transitions[0] with { Conditions = conditions }, idle.Transitions[1]] }, sample.States[1]],
        };
    }

    public IReadOnlyList<AnimatorConditionData> ConditionsOf(TransitionOwner owner) =>
        AnimatorControllerEdit.TransitionsOf(Data, owner)[0].Conditions;

    /// <summary>1 つの操作が、履歴を 1 つ増やし、Undo 1 回で書いた文字列が前に戻る。</summary>
    public void AssertUndoneOnce(string name, Action run)
    {
        var (before, count) = (Text, Undo.UndoCount);
        run();
        Assert.True(Text != before, $"{name}: 値が変わらない");
        Assert.True(Undo.UndoCount == count + 1, $"{name}: 履歴が {Undo.UndoCount - count} 個増えた");
        Undo.Undo();
        Assert.True(Text == before, $"{name}: Undo で戻らない");
    }

    /// <summary>値も履歴も変わらない。</summary>
    public void AssertUnchanged(Action run)
    {
        var (before, count) = (Text, Undo.UndoCount);
        run();
        Assert.Equal(before, Text);
        Assert.Equal(count, Undo.UndoCount);
    }

    public void Change(Func<AnimatorControllerData, AnimatorControllerData> change)
    {
        Undo.Execute(AnimatorControllerCommands.Set(Document, "Test", change));
    }

    private static AnimatorTransitionData Transition(long fileId, long destination)
    {
        return new AnimatorTransitionData { FileId = fileId, Destination = destination, Conditions = [Speed(1), Speed(2)] };
    }
}
