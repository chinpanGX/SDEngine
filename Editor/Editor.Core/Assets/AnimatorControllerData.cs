using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Assets;

// 番号は、どれも Unity と C++（AnimatorControllerFile.h）と同じ。
public enum AnimatorParameterType
{
    Float = 1,
    Int = 3,
    Bool = 4,
    Trigger = 9,
}

public enum AnimatorConditionMode
{
    If = 1,
    IfNot = 2,
    Greater = 3,
    Less = 4,
    Equals = 6,
    NotEqual = 7,
}

public enum TransitionInterruptionSource
{
    None = 0,
    CurrentState = 1,
    NextState = 2,
    CurrentStateThenNextState = 3,
    NextStateThenCurrentState = 4,
}

/// <summary>図の上の位置。</summary>
public readonly record struct GraphPosition(float X, float Y);

/// <summary>状態の Motion。<paramref name="Guid"/> が空のものは、同じファイルの中の <paramref name="FileId"/> を指す。</summary>
public sealed record AnimatorMotionReference(long FileId, string Guid, int Type);

public sealed record AnimatorParameterData
{
    public string Name { get; init; } = string.Empty;

    public AnimatorParameterType Type { get; init; } = AnimatorParameterType.Float;

    public float DefaultFloat { get; init; }

    public int DefaultInt { get; init; }

    /// <summary>Trigger の初めの値にも使う。</summary>
    public bool DefaultBool { get; init; }

    /// <summary>読んだ要素の木。新しく作った値では null。並べ替えと Undo のあとも知らない項目を書き戻せるように、値に持つ。</summary>
    internal YamlNode? Source { get; init; }
}

public sealed record AnimatorConditionData(string Parameter, AnimatorConditionMode Mode, float Threshold)
{
    /// <summary>読んだ要素の木。新しく作った値では null。</summary>
    internal YamlNode? Source { get; init; }
}

/// <summary>状態か Any State からの遷移。</summary>
public sealed record AnimatorTransitionData
{
    public required long FileId { get; init; }

    /// <summary>行き先の状態の FileId。null は Exit。</summary>
    public long? Destination { get; init; }

    public IReadOnlyList<AnimatorConditionData> Conditions { get; init; } = [];

    public bool HasExitTime { get; init; } = true;

    public float ExitTime { get; init; } = 0.75f;

    public bool HasFixedDuration { get; init; } = true;

    public float Duration { get; init; } = 0.25f;

    public float Offset { get; init; }

    public TransitionInterruptionSource InterruptionSource { get; init; }

    public bool OrderedInterruption { get; init; } = true;

    public bool CanTransitionToSelf { get; init; } = true;
}

public sealed record AnimatorEntryTransitionData(long FileId, long Destination, IReadOnlyList<AnimatorConditionData> Conditions);

public sealed record AnimatorStateData
{
    public required long FileId { get; init; }

    public string Name { get; init; } = string.Empty;

    public AnimatorMotionReference? Motion { get; init; }

    public float Speed { get; init; } = 1.0f;

    /// <summary>Speed に掛けるパラメータ。null は「なし」。</summary>
    public string? SpeedParameter { get; init; }

    public bool Loop { get; init; } = true;

    public GraphPosition Position { get; init; }

    public IReadOnlyList<AnimatorTransitionData> Transitions { get; init; } = [];

    /// <summary>読んだ <c>m_ChildStates</c> の要素の木。新しく作った値では null。</summary>
    internal YamlNode? ChildSource { get; init; }
}

/// <summary>Animator Controller の値。不変。無い状態を指す番号も、画面で直せるように、そのまま持つ。</summary>
public sealed record AnimatorControllerData
{
    public IReadOnlyList<AnimatorParameterData> Parameters { get; init; } = [];

    public IReadOnlyList<AnimatorStateData> States { get; init; } = [];

    public IReadOnlyList<AnimatorTransitionData> AnyStateTransitions { get; init; } = [];

    public IReadOnlyList<AnimatorEntryTransitionData> EntryTransitions { get; init; } = [];

    /// <summary>既定の状態の FileId。0 は「なし」。</summary>
    public long DefaultState { get; init; }

    public GraphPosition AnyStatePosition { get; init; } = new(50, 20);

    public GraphPosition EntryPosition { get; init; } = new(50, 120);

    public GraphPosition ExitPosition { get; init; } = new(800, 120);

    /// <summary>状態からたどれる Blend Tree の全部。中の木も、並びに 1 つずつ持つ。</summary>
    public IReadOnlyList<BlendTreeData> BlendTrees { get; init; } = [];
}
