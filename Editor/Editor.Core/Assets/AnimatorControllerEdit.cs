using System.Globalization;

namespace SDEngine.Editor.Core.Assets;

/// <summary>名前か番号が合わない、断る操作のとき。文に理由が入る。</summary>
public sealed class AnimatorControllerEditException(string message) : Exception(message);

/// <summary>遷移の持ち主。状態の番号、Any State、Entry のどれか。</summary>
public readonly record struct TransitionOwner
{
    private enum OwnerKind
    {
        State,
        AnyState,
        Entry,
    }

    private readonly OwnerKind _kind;

    private TransitionOwner(OwnerKind kind, long fileId)
    {
        _kind = kind;
        FileId = fileId;
    }

    public static TransitionOwner AnyState { get; } = new(OwnerKind.AnyState, 0);

    public static TransitionOwner Entry { get; } = new(OwnerKind.Entry, 0);

    internal bool IsAnyState => _kind == OwnerKind.AnyState;

    internal bool IsEntry => _kind == OwnerKind.Entry;

    /// <summary>状態の番号。Any State と Entry では 0。</summary>
    internal long FileId { get; }

    public static TransitionOwner State(long fileId)
    {
        return new TransitionOwner(OwnerKind.State, fileId);
    }
}

/// <summary>図に 1 つずつある、状態でない箱。</summary>
public enum AnimatorFixedNode
{
    Entry,
    AnyState,
    Exit,
}

/// <summary>
/// Animator Controller の編集。どの関数も、渡した値を変えずに、新しい値を返す。index は持ち主の一覧の 0 からの番号。
/// 断るときは、どれも <see cref="AnimatorControllerEditException"/> を投げる。
/// 変更の関数が値を見るのは、変わった項目だけ。読んだファイルに直っていない項目が残っていても、ほかの項目を直せるようにするため。
/// </summary>
public static class AnimatorControllerEdit
{
    public static AnimatorStateData FindState(AnimatorControllerData data, string name)
    {
        return data.States.FirstOrDefault(state => state.Name == name) ?? throw new AnimatorControllerEditException($"状態が無い: {name}");
    }

    public static AnimatorParameterData FindParameter(AnimatorControllerData data, string name)
    {
        return data.Parameters.FirstOrDefault(parameter => parameter.Name == name)
            ?? throw new AnimatorControllerEditException($"パラメータが無い: {name}");
    }

    /// <summary>最後に足す。</summary>
    public static AnimatorControllerData AddParameter(AnimatorControllerData data, AnimatorParameterData parameter)
    {
        Require(parameter.Name.Length > 0, "パラメータの名前が空");
        Require(data.Parameters.All(other => other.Name != parameter.Name), $"同じ名前のパラメータがある: {parameter.Name}");
        Require(Enum.IsDefined(parameter.Type), $"パラメータの種類が無い: {(int)parameter.Type}");
        RequireFiniteDefault(parameter);
        return data with { Parameters = [.. data.Parameters, parameter] };
    }

    /// <summary>条件、Speed、Blend Tree に使っていれば断る。文に、使っている場所を全部入れる。</summary>
    public static AnimatorControllerData RemoveParameter(AnimatorControllerData data, string name)
    {
        var parameter = FindParameter(data, name);
        var places = PlacesOf(data, name).ToList();
        Require(places.Count == 0, $"パラメータ {name} は使われている: {string.Join("、", places)}");
        return data with { Parameters = RemoveAt(data.Parameters, IndexOf(data.Parameters, parameter)) };
    }

    /// <summary>名前を変える。条件、Speed、Blend Tree の参照も、同じ名前に直す。</summary>
    public static AnimatorControllerData RenameParameter(AnimatorControllerData data, string name, string newName)
    {
        var parameter = FindParameter(data, name);
        Require(newName.Length > 0, "パラメータの名前が空");
        Require(
            data.Parameters.All(other => ReferenceEquals(other, parameter) || other.Name != newName), $"同じ名前のパラメータがある: {newName}");
        if (name == newName)
        {
            return data;
        }
        return data with
        {
            Parameters = ReplaceAt(data.Parameters, IndexOf(data.Parameters, parameter), parameter with { Name = newName }),
            States =
            [
                .. data.States.Select(state => state with
                {
                    SpeedParameter = state.SpeedParameter == name ? newName : state.SpeedParameter,
                    Transitions = [.. state.Transitions.Select(transition => transition with { Conditions = Renamed(transition.Conditions) })],
                }),
            ],
            AnyStateTransitions =
                [.. data.AnyStateTransitions.Select(transition => transition with { Conditions = Renamed(transition.Conditions) })],
            EntryTransitions = [.. data.EntryTransitions.Select(transition => transition with { Conditions = Renamed(transition.Conditions) })],
            BlendTrees =
            [
                .. data.BlendTrees.Select(tree => tree with
                {
                    ParameterX = tree.ParameterX == name ? newName : tree.ParameterX,
                    ParameterY = tree.ParameterY == name ? newName : tree.ParameterY,
                }),
            ],
        };

        IReadOnlyList<AnimatorConditionData> Renamed(IReadOnlyList<AnimatorConditionData> conditions)
        {
            return [.. conditions.Select(condition => condition.Parameter == name ? condition with { Parameter = newName } : condition)];
        }
    }

    public static AnimatorControllerData SetFixedNodePosition(AnimatorControllerData data, AnimatorFixedNode node, GraphPosition position)
    {
        RequirePosition(position);
        return node switch
        {
            AnimatorFixedNode.Entry => data with { EntryPosition = position },
            AnimatorFixedNode.AnyState => data with { AnyStatePosition = position },
            AnimatorFixedNode.Exit => data with { ExitPosition = position },
            _ => throw new AnimatorControllerEditException($"箱の種類が無い: {(int)node}"),
        };
    }

    /// <summary>重なれば、後ろに空白と 0 からの番号を付ける。</summary>
    internal static string MakeUniqueName(string name, IEnumerable<string> used)
    {
        var names = used.ToHashSet();
        var unique = name;
        for (var number = 0; names.Contains(unique); number++)
        {
            unique = string.Create(CultureInfo.InvariantCulture, $"{name} {number}");
        }
        return unique;
    }

    /// <param name="change">種類に合う初めの値だけを変えてよい。渡された値の <c>with</c> で書く。</param>
    public static AnimatorControllerData SetParameter(
        AnimatorControllerData data, string name, Func<AnimatorParameterData, AnimatorParameterData> change)
    {
        var before = FindParameter(data, name);
        var after = change(before);
        RequireUnchanged(before.Name == after.Name, nameof(after.Name));
        RequireUnchanged(before.Type == after.Type, nameof(after.Type));
        var isFloat = before.Type == AnimatorParameterType.Float;
        var isBool = before.Type is AnimatorParameterType.Bool or AnimatorParameterType.Trigger;
        RequireUnchanged(isFloat || before.DefaultFloat == after.DefaultFloat, nameof(after.DefaultFloat));
        RequireUnchanged(before.Type == AnimatorParameterType.Int || before.DefaultInt == after.DefaultInt, nameof(after.DefaultInt));
        RequireUnchanged(isBool || before.DefaultBool == after.DefaultBool, nameof(after.DefaultBool));
        RequireUnchanged(ReferenceEquals(before.Source, after.Source), nameof(after.Source));
        if (before.DefaultFloat != after.DefaultFloat)
        {
            RequireFiniteDefault(after);
        }
        return data with { Parameters = ReplaceAt(data.Parameters, IndexOf(data.Parameters, before), after) };
    }

    /// <summary>最後に足す。既定の状態が無ければ、足した状態を既定にする。</summary>
    public static AnimatorControllerData AddState(AnimatorControllerData data, AnimatorStateData state)
    {
        RequireStateName(data, state);
        RequireStateSpeed(state);
        RequireStatePosition(state);
        RequireSpeedParameter(data, state);
        return data with
        {
            States = [.. data.States, state],
            DefaultState = data.DefaultState == 0 ? state.FileId : data.DefaultState,
        };
    }

    /// <summary>その状態から出る遷移と、その状態へ行く遷移も消す。既定の状態だったら、残った 1 つ目を既定にする。</summary>
    public static AnimatorControllerData RemoveState(AnimatorControllerData data, long state)
    {
        var index = StateIndex(data, state);
        var states = RemoveAt(data.States, index)
            .Select(other => other with { Transitions = [.. other.Transitions.Where(transition => transition.Destination != state)] })
            .ToList();
        return BlendTreeEdit.Prune(data with
        {
            States = states,
            AnyStateTransitions = [.. data.AnyStateTransitions.Where(transition => transition.Destination != state)],
            EntryTransitions = [.. data.EntryTransitions.Where(transition => transition.Destination != state)],
            DefaultState = data.DefaultState != state ? data.DefaultState : states.Count > 0 ? states[0].FileId : 0,
        });
    }

    /// <param name="change">番号と遷移のほかを変えてよい。渡された値の <c>with</c> で書く。</param>
    public static AnimatorControllerData SetState(
        AnimatorControllerData data, long state, Func<AnimatorStateData, AnimatorStateData> change)
    {
        var index = StateIndex(data, state);
        var before = data.States[index];
        var after = change(before);
        RequireUnchanged(before.FileId == after.FileId, nameof(after.FileId));
        RequireUnchanged(ReferenceEquals(before.Transitions, after.Transitions), nameof(after.Transitions));
        RequireUnchanged(ReferenceEquals(before.ChildSource, after.ChildSource), nameof(after.ChildSource));
        if (before.Name != after.Name)
        {
            RequireStateName(data, after);
        }
        if (before.Speed != after.Speed)
        {
            RequireStateSpeed(after);
        }
        if (before.Position != after.Position)
        {
            RequireStatePosition(after);
        }
        if (before.SpeedParameter != after.SpeedParameter)
        {
            RequireSpeedParameter(data, after);
        }
        return BlendTreeEdit.Prune(data with { States = ReplaceAt(data.States, index, after) });
    }

    public static AnimatorControllerData SetDefaultState(AnimatorControllerData data, long state)
    {
        StateIndex(data, state);
        return data with { DefaultState = state };
    }

    /// <summary>最後に足す。Any State の遷移では、Has Exit Time をオフにする。</summary>
    /// <param name="destination">null なら Exit。Entry の遷移では断る。</param>
    public static AnimatorControllerData AddTransition(AnimatorControllerData data, TransitionOwner owner, long fileId, long? destination)
    {
        RequireDestination(data, owner, destination);
        if (owner.IsEntry)
        {
            return data with { EntryTransitions = [.. data.EntryTransitions, new AnimatorEntryTransitionData(fileId, destination!.Value, [])] };
        }
        var transition = new AnimatorTransitionData { FileId = fileId, Destination = destination, HasExitTime = !owner.IsAnyState };
        return WithTransitions(data, owner, [.. Transitions(data, owner), transition]);
    }

    public static AnimatorControllerData RemoveTransition(AnimatorControllerData data, TransitionOwner owner, int index)
    {
        RequireTransition(data, owner, index);
        return owner.IsEntry
            ? data with { EntryTransitions = RemoveAt(data.EntryTransitions, index) }
            : WithTransitions(data, owner, RemoveAt(Transitions(data, owner), index));
    }

    /// <summary>行き先と条件のほかの項目を変える。Entry の遷移では断る。Entry が持つのは、行き先と条件だけのため。</summary>
    /// <param name="change">番号、行き先、条件のほかを変えてよい。渡された値の <c>with</c> で書く。</param>
    public static AnimatorControllerData SetTransition(
        AnimatorControllerData data, TransitionOwner owner, int index, Func<AnimatorTransitionData, AnimatorTransitionData> change)
    {
        Require(!owner.IsEntry, "Entry の遷移は、行き先と条件だけを持つ");
        RequireTransition(data, owner, index);
        var before = Transitions(data, owner)[index];
        var after = change(before);
        RequireUnchanged(before.FileId == after.FileId, nameof(after.FileId));
        RequireUnchanged(before.Destination == after.Destination, nameof(after.Destination));
        RequireUnchanged(ReferenceEquals(before.Conditions, after.Conditions), nameof(after.Conditions));
        RequireTime(before.ExitTime, after.ExitTime, nameof(after.ExitTime));
        RequireTime(before.Duration, after.Duration, nameof(after.Duration));
        RequireTime(before.Offset, after.Offset, nameof(after.Offset));
        Require(before.InterruptionSource == after.InterruptionSource || Enum.IsDefined(after.InterruptionSource),
            $"Interruption Source が無い: {(int)after.InterruptionSource}");
        Require(owner.IsAnyState || before.CanTransitionToSelf == after.CanTransitionToSelf,
            "Can Transition To Self は、Any State の遷移だけで変えられる");
        return WithTransitions(data, owner, ReplaceAt(Transitions(data, owner), index, after));
    }

    /// <param name="destination">null なら Exit。Entry の遷移では断る。</param>
    public static AnimatorControllerData SetDestination(AnimatorControllerData data, TransitionOwner owner, int index, long? destination)
    {
        RequireTransition(data, owner, index);
        RequireDestination(data, owner, destination);
        if (owner.IsEntry)
        {
            var entry = data.EntryTransitions[index] with { Destination = destination!.Value };
            return data with { EntryTransitions = ReplaceAt(data.EntryTransitions, index, entry) };
        }
        var transitions = Transitions(data, owner);
        return WithTransitions(data, owner, ReplaceAt(transitions, index, transitions[index] with { Destination = destination }));
    }

    /// <summary>最後に足す。</summary>
    public static AnimatorControllerData AddCondition(
        AnimatorControllerData data, TransitionOwner owner, int index, AnimatorConditionData condition)
    {
        var conditions = Conditions(data, owner, index);
        RequireConditionMode(data, condition);
        RequireThreshold(condition);
        return WithConditions(data, owner, index, [.. conditions, condition]);
    }

    public static AnimatorControllerData RemoveCondition(AnimatorControllerData data, TransitionOwner owner, int index, int condition)
    {
        RequireCondition(data, owner, index, condition);
        return WithConditions(data, owner, index, RemoveAt(Conditions(data, owner, index), condition));
    }

    /// <summary>条件を入れ替える。読んだ要素の知らない項目は残す。</summary>
    public static AnimatorControllerData SetCondition(
        AnimatorControllerData data, TransitionOwner owner, int index, int condition, AnimatorConditionData value)
    {
        var conditions = Conditions(data, owner, index);
        RequireCondition(data, owner, index, condition);
        var before = conditions[condition];
        if (before.Parameter != value.Parameter || before.Mode != value.Mode)
        {
            RequireConditionMode(data, value);
        }
        // != だと、NaN がいつも「変わった」になる。
        if (!before.Threshold.Equals(value.Threshold))
        {
            RequireThreshold(value);
        }
        return WithConditions(data, owner, index, ReplaceAt(conditions, condition, value with { Source = before.Source }));
    }

    /// <summary>条件のパラメータを替える。比べ方は、その種類の 1 つ目にする。Int なら、しきい値を切り下げる。</summary>
    public static AnimatorControllerData SetConditionParameter(
        AnimatorControllerData data, TransitionOwner owner, int index, int condition, string parameter)
    {
        RequireCondition(data, owner, index, condition);
        var before = Conditions(data, owner, index)[condition];
        if (before.Parameter == parameter)
        {
            return data;
        }
        var type = FindParameter(data, parameter).Type;
        return SetCondition(data, owner, index, condition, before with
        {
            Parameter = parameter,
            Mode = AllowedModes(type)[0],
            Threshold = type == AnimatorParameterType.Int ? MathF.Floor(before.Threshold) : before.Threshold,
        });
    }

    /// <summary><paramref name="from"/> の条件を抜いて、<paramref name="to"/> に入れる。</summary>
    public static AnimatorControllerData MoveCondition(AnimatorControllerData data, TransitionOwner owner, int index, int from, int to)
    {
        RequireCondition(data, owner, index, from);
        RequireCondition(data, owner, index, to);
        return WithConditions(data, owner, index, Move(Conditions(data, owner, index), from, to));
    }

    /// <summary><paramref name="from"/> の遷移を抜いて、<paramref name="to"/> に入れる。</summary>
    public static AnimatorControllerData MoveTransition(AnimatorControllerData data, TransitionOwner owner, int from, int to)
    {
        RequireTransition(data, owner, from);
        RequireTransition(data, owner, to);
        return owner.IsEntry
            ? data with { EntryTransitions = Move(data.EntryTransitions, from, to) }
            : WithTransitions(data, owner, Move(Transitions(data, owner), from, to));
    }

    /// <summary>その種類で使える比べ方。並びは、画面の選択肢の順。</summary>
    public static IReadOnlyList<AnimatorConditionMode> AllowedModes(AnimatorParameterType type)
    {
        return type switch
        {
            AnimatorParameterType.Float => [AnimatorConditionMode.Greater, AnimatorConditionMode.Less],
            AnimatorParameterType.Int =>
                [AnimatorConditionMode.Greater, AnimatorConditionMode.Less, AnimatorConditionMode.Equals, AnimatorConditionMode.NotEqual],
            AnimatorParameterType.Bool => [AnimatorConditionMode.If, AnimatorConditionMode.IfNot],
            AnimatorParameterType.Trigger => [AnimatorConditionMode.If],
            _ => [],
        };
    }

    public static bool IsModeAllowed(AnimatorParameterType type, AnimatorConditionMode mode)
    {
        return AllowedModes(type).Contains(mode);
    }

    internal static void Require(bool condition, string message)
    {
        if (!condition)
        {
            throw new AnimatorControllerEditException(message);
        }
    }

    internal static void RequireUnchanged(bool unchanged, string field)
    {
        Require(unchanged, $"変えられない項目: {field}");
    }

    private static void RequireFiniteDefault(AnimatorParameterData parameter)
    {
        Require(float.IsFinite(parameter.DefaultFloat), "初めの値が有限の数でない");
    }

    private static void RequireStateName(AnimatorControllerData data, AnimatorStateData state)
    {
        Require(state.Name.Length > 0, "状態の名前が空");
        Require(data.States.All(other => other.FileId == state.FileId || other.Name != state.Name), $"同じ名前の状態がある: {state.Name}");
    }

    private static void RequireStateSpeed(AnimatorStateData state)
    {
        Require(float.IsFinite(state.Speed), "Speed が有限の数でない");
    }

    private static void RequireStatePosition(AnimatorStateData state)
    {
        RequirePosition(state.Position);
    }

    internal static void RequirePosition(GraphPosition position)
    {
        Require(float.IsFinite(position.X) && float.IsFinite(position.Y), "位置が有限の数でない");
    }

    private static void RequireSpeedParameter(AnimatorControllerData data, AnimatorStateData state)
    {
        if (state.SpeedParameter is not { } name)
        {
            return;
        }
        var parameter = data.Parameters.FirstOrDefault(other => other.Name == name);
        Require(parameter is not null, $"Speed に掛けるパラメータが無い: {name}");
        Require(parameter!.Type == AnimatorParameterType.Float, $"Speed に掛けるパラメータが Float でない: {name}");
    }

    private static void RequireTime(float before, float after, string field)
    {
        if (before == after)
        {
            return;
        }
        Require(float.IsFinite(after), $"{field} が有限の数でない");
        Require(after >= 0, string.Create(CultureInfo.InvariantCulture, $"{field} は 0 以上にする: {after}"));
    }

    private static void RequireConditionMode(AnimatorControllerData data, AnimatorConditionData condition)
    {
        var type = FindParameter(data, condition.Parameter).Type;
        Require(IsModeAllowed(type, condition.Mode), $"比べ方 {condition.Mode} は、{type} のパラメータ {condition.Parameter} に使えない");
    }

    private static void RequireThreshold(AnimatorConditionData condition)
    {
        Require(float.IsFinite(condition.Threshold), "しきい値が有限の数でない");
    }

    private static void RequireDestination(AnimatorControllerData data, TransitionOwner owner, long? destination)
    {
        if (destination is { } state)
        {
            StateIndex(data, state);
            return;
        }
        Require(!owner.IsEntry, "Entry の遷移は Exit へ行けない");
    }

    private static void RequireTransition(AnimatorControllerData data, TransitionOwner owner, int index)
    {
        var count = owner.IsEntry ? data.EntryTransitions.Count : Transitions(data, owner).Count;
        Require(index >= 0 && index < count, $"遷移の番号が無い: {index}（{OwnerName(data, owner)} の遷移は {count} 個）");
    }

    private static void RequireCondition(AnimatorControllerData data, TransitionOwner owner, int index, int condition)
    {
        var count = Conditions(data, owner, index).Count;
        Require(condition >= 0 && condition < count,
            $"条件の番号が無い: {condition}（{OwnerName(data, owner)} の遷移 {index} の条件は {count} 個）");
    }

    private static int StateIndex(AnimatorControllerData data, long fileId)
    {
        for (var i = 0; i < data.States.Count; i++)
        {
            if (data.States[i].FileId == fileId)
            {
                return i;
            }
        }
        throw new AnimatorControllerEditException($"状態が無い: {fileId}");
    }

    internal static string OwnerName(AnimatorControllerData data, TransitionOwner owner)
    {
        return owner.IsAnyState ? "Any State" : owner.IsEntry ? "Entry" : data.States[StateIndex(data, owner.FileId)].Name;
    }

    /// <summary>その番号の遷移の、持ち主の一覧での位置。持ち主か遷移が無ければ -1。</summary>
    internal static int TransitionIndex(AnimatorControllerData data, TransitionOwner owner, long fileId)
    {
        return TransitionsOf(data, owner).Select(transition => transition.FileId).ToList().IndexOf(fileId);
    }

    /// <summary>持ち主の遷移の、どの持ち主でも同じ形の部分。持ち主の状態が無ければ空。</summary>
    internal static IReadOnlyList<(long FileId, long? Destination, IReadOnlyList<AnimatorConditionData> Conditions)> TransitionsOf(
        AnimatorControllerData data, TransitionOwner owner)
    {
        if (owner.IsEntry)
        {
            return [.. data.EntryTransitions.Select(transition => (transition.FileId, (long?)transition.Destination, transition.Conditions))];
        }
        var transitions = owner.IsAnyState
            ? data.AnyStateTransitions
            : data.States.FirstOrDefault(state => state.FileId == owner.FileId)?.Transitions ?? [];
        return [.. transitions.Select(transition => (transition.FileId, transition.Destination, transition.Conditions))];
    }

    // Entry の遷移は型が違うので、呼ぶ側で分ける。
    internal static IReadOnlyList<AnimatorTransitionData> Transitions(AnimatorControllerData data, TransitionOwner owner)
    {
        return owner.IsAnyState ? data.AnyStateTransitions : data.States[StateIndex(data, owner.FileId)].Transitions;
    }

    private static AnimatorControllerData WithTransitions(
        AnimatorControllerData data, TransitionOwner owner, IReadOnlyList<AnimatorTransitionData> transitions)
    {
        if (owner.IsAnyState)
        {
            return data with { AnyStateTransitions = transitions };
        }
        var index = StateIndex(data, owner.FileId);
        return data with { States = ReplaceAt(data.States, index, data.States[index] with { Transitions = transitions }) };
    }

    private static IReadOnlyList<AnimatorConditionData> Conditions(AnimatorControllerData data, TransitionOwner owner, int index)
    {
        RequireTransition(data, owner, index);
        return owner.IsEntry ? data.EntryTransitions[index].Conditions : Transitions(data, owner)[index].Conditions;
    }

    private static AnimatorControllerData WithConditions(
        AnimatorControllerData data, TransitionOwner owner, int index, IReadOnlyList<AnimatorConditionData> conditions)
    {
        if (owner.IsEntry)
        {
            var entry = data.EntryTransitions[index] with { Conditions = conditions };
            return data with { EntryTransitions = ReplaceAt(data.EntryTransitions, index, entry) };
        }
        var transitions = Transitions(data, owner);
        return WithTransitions(data, owner, ReplaceAt(transitions, index, transitions[index] with { Conditions = conditions }));
    }

    private static IEnumerable<string> PlacesOf(AnimatorControllerData data, string parameter)
    {
        return data.States.SelectMany(state => Places(state.Name, state.Transitions.Select(transition => transition.Conditions)))
            .Concat(Places("Any State", data.AnyStateTransitions.Select(transition => transition.Conditions)))
            .Concat(Places("Entry", data.EntryTransitions.Select(transition => transition.Conditions)))
            .Concat(data.States.Where(state => state.SpeedParameter == parameter).Select(state => $"{state.Name} の Speed"))
            .Concat(data.BlendTrees
                .Where(tree => tree.ParameterX == parameter || (tree.Type != BlendTreeType.Simple1D && tree.ParameterY == parameter))
                .Select(tree => $"Blend Tree {tree.Name} の Parameter"));

        IEnumerable<string> Places(string owner, IEnumerable<IReadOnlyList<AnimatorConditionData>> transitions)
        {
            return transitions.SelectMany((conditions, transition) => conditions
                .Select((condition, index) => (condition.Parameter, Text: $"{owner} の遷移 {transition} の条件 {index}"))
                .Where(place => place.Parameter == parameter)
                .Select(place => place.Text));
        }
    }

    private static int IndexOf(IReadOnlyList<AnimatorParameterData> parameters, AnimatorParameterData parameter)
    {
        return parameters.TakeWhile(other => !ReferenceEquals(other, parameter)).Count();
    }

    internal static List<T> RemoveAt<T>(IReadOnlyList<T> list, int index)
    {
        return [.. list.Where((_, i) => i != index)];
    }

    internal static List<T> Move<T>(IReadOnlyList<T> list, int from, int to)
    {
        var moved = RemoveAt(list, from);
        moved.Insert(to, list[from]);
        return moved;
    }

    internal static List<T> ReplaceAt<T>(IReadOnlyList<T> list, int index, T value)
    {
        return [.. list.Select((item, i) => i == index ? value : item)];
    }
}
