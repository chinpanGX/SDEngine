using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;

namespace SDEngine.Editor.Cli;

/// <summary>
/// Animator Controller の操作（<c>animator</c> のグループ）。編集はエディタと同じ <see cref="AnimatorControllerEdit"/> と
/// <see cref="AnimatorControllerCommands"/> で行う。書く動詞は、書いたあとの中身を <c>list</c> と同じ形で返す。
/// </summary>
public static class AnimatorVerbs
{
    private const string MotionExtension = ".vrma";

    // 図は画面を作るまで見えないので、箱が重ならない所に縦に並べる。
    private const float DefaultStateX = 300;
    private const float DefaultStateSpacingY = 100;

    /// <summary><c>animator create &lt;フォルダ&gt; [--name]</c>: 新規作成と同じ、空の Controller と <c>.meta</c> を作る。</summary>
    public static JsonNode Create(CliContext context, CliArguments arguments)
    {
        var folder = AssetVerbs.Relative(context, arguments.Positionals[0]);
        var created = new AssetFactory(AssetVerbs.RequireDatabase(context), context.Schema)
            .Create(AssetKind.AnimatorController, folder, arguments.Get("name"));
        return AssetVerbs.AssetJson(created.Path, created.Guid);
    }

    /// <summary><c>animator list &lt;アセット&gt;</c>: パラメータ、状態、遷移、条件を全部返す。</summary>
    public static JsonNode List(CliContext context, CliArguments arguments)
    {
        var source = Source(context, arguments);
        return ControllerJson(context, Load(source, source).Data);
    }

    public static JsonNode AddParameter(CliContext context, CliArguments arguments)
    {
        var parameter = new AnimatorParameterData
        {
            Name = arguments.Positionals[1],
            Type = ParseName<AnimatorParameterType>(arguments.Positionals[2]),
        };
        if (arguments.Get("default") is { } value)
        {
            parameter = WithDefault(parameter, value);
        }
        return Edit(context, arguments, "Add Parameter", data => AnimatorControllerEdit.AddParameter(data, parameter));
    }

    public static JsonNode RemoveParameter(CliContext context, CliArguments arguments)
    {
        return Edit(context, arguments, "Remove Parameter", data => AnimatorControllerEdit.RemoveParameter(data, arguments.Positionals[1]));
    }

    public static JsonNode SetParameter(CliContext context, CliArguments arguments)
    {
        return Edit(context, arguments, "Change Parameter", data => AnimatorControllerEdit.SetParameter(
            data, arguments.Positionals[1], parameter => WithDefault(parameter, arguments.Positionals[2])));
    }

    public static JsonNode AddState(CliContext context, CliArguments arguments)
    {
        var motion = arguments.Get("motion") is { } path ? ParseMotion(context, path) : null;
        return Edit(context, arguments, "Add State", (document, data) => AnimatorControllerEdit.AddState(data, new AnimatorStateData
        {
            FileId = document.NewFileId(),
            Name = arguments.Positionals[1],
            Motion = motion,
            Position = new GraphPosition(
                arguments.Get("x") is { } x ? InputVerbs.ParseFloat(x) : DefaultStateX,
                arguments.Get("y") is { } y ? InputVerbs.ParseFloat(y) : data.States.Count * DefaultStateSpacingY),
        }));
    }

    public static JsonNode RemoveState(CliContext context, CliArguments arguments)
    {
        return Edit(context, arguments, "Remove State", data => AnimatorControllerEdit.RemoveState(data, StateId(data, arguments.Positionals[1])));
    }

    /// <summary><c>animator set-state &lt;アセット&gt; &lt;名前&gt; &lt;項目&gt; &lt;値&gt;</c>: 状態の 1 つの項目を書く。</summary>
    public static JsonNode SetState(CliContext context, CliArguments arguments)
    {
        var field = arguments.Positionals[2];
        var value = arguments.Positionals[3];
        Func<AnimatorStateData, AnimatorStateData> change = field switch
        {
            "name" => state => state with { Name = value },
            "motion" => state => state with { Motion = value.Length > 0 ? ParseMotion(context, value) : null },
            "speed" => state => state with { Speed = InputVerbs.ParseFloat(value) },
            "speedParameter" => state => state with { SpeedParameter = value.Length > 0 ? value : null },
            "loop" => state => state with { Loop = InputVerbs.ParseBool(value) },
            "x" => state => state with { Position = state.Position with { X = InputVerbs.ParseFloat(value) } },
            "y" => state => state with { Position = state.Position with { Y = InputVerbs.ParseFloat(value) } },
            _ => throw new CliException($"無い項目: {field}"),
        };
        return Edit(context, arguments, "Change State",
            data => AnimatorControllerEdit.SetState(data, StateId(data, arguments.Positionals[1]), change));
    }

    public static JsonNode SetDefaultState(CliContext context, CliArguments arguments)
    {
        return Edit(context, arguments, "Set Default State",
            data => AnimatorControllerEdit.SetDefaultState(data, StateId(data, arguments.Positionals[1])));
    }

    public static JsonNode AddTransition(CliContext context, CliArguments arguments)
    {
        var owner = Owner(arguments);
        var destination = arguments.Get("destination");
        if ((destination is not null) == arguments.Has("exit"))
        {
            throw new CliUsageException("行き先は --destination <状態> か --exit のどちらか 1 つにする");
        }
        return Edit(context, arguments, "Add Transition", (document, data) => AnimatorControllerEdit.AddTransition(
            data, owner(data), document.NewFileId(), destination is null ? null : StateId(data, destination)));
    }

    public static JsonNode RemoveTransition(CliContext context, CliArguments arguments)
    {
        var owner = Owner(arguments);
        var index = InputVerbs.ParseInt(arguments.Positionals[1]);
        return Edit(context, arguments, "Remove Transition", data => AnimatorControllerEdit.RemoveTransition(data, owner(data), index));
    }

    /// <summary><c>animator set-transition &lt;アセット&gt; &lt;番号&gt; &lt;項目&gt; &lt;値&gt;</c>: 遷移の 1 つの項目を書く。</summary>
    public static JsonNode SetTransition(CliContext context, CliArguments arguments)
    {
        var owner = Owner(arguments);
        var index = InputVerbs.ParseInt(arguments.Positionals[1]);
        var field = arguments.Positionals[2];
        var value = arguments.Positionals[3];
        if (field == "destination")
        {
            return Edit(context, arguments, "Change Transition", data => AnimatorControllerEdit.SetDestination(
                data, owner(data), index, value.Length > 0 ? StateId(data, value) : null));
        }
        Func<AnimatorTransitionData, AnimatorTransitionData> change = field switch
        {
            "hasExitTime" => transition => transition with { HasExitTime = InputVerbs.ParseBool(value) },
            "exitTime" => transition => transition with { ExitTime = InputVerbs.ParseFloat(value) },
            "fixedDuration" => transition => transition with { HasFixedDuration = InputVerbs.ParseBool(value) },
            "duration" => transition => transition with { Duration = InputVerbs.ParseFloat(value) },
            "offset" => transition => transition with { Offset = InputVerbs.ParseFloat(value) },
            "interruptionSource" => transition => transition with { InterruptionSource = ParseName<TransitionInterruptionSource>(value) },
            "orderedInterruption" => transition => transition with { OrderedInterruption = InputVerbs.ParseBool(value) },
            "canTransitionToSelf" => transition => transition with { CanTransitionToSelf = InputVerbs.ParseBool(value) },
            _ => throw new CliException($"無い項目: {field}"),
        };
        return Edit(context, arguments, "Change Transition", data => AnimatorControllerEdit.SetTransition(data, owner(data), index, change));
    }

    public static JsonNode AddCondition(CliContext context, CliArguments arguments)
    {
        var owner = Owner(arguments);
        var index = InputVerbs.ParseInt(arguments.Positionals[1]);
        var condition = new AnimatorConditionData(
            arguments.Positionals[2],
            ParseName<AnimatorConditionMode>(arguments.Positionals[3]),
            arguments.Get("threshold") is { } threshold ? InputVerbs.ParseFloat(threshold) : 0);
        return Edit(context, arguments, "Add Condition", data => AnimatorControllerEdit.AddCondition(data, owner(data), index, condition));
    }

    public static JsonNode RemoveCondition(CliContext context, CliArguments arguments)
    {
        var owner = Owner(arguments);
        var index = InputVerbs.ParseInt(arguments.Positionals[1]);
        var condition = InputVerbs.ParseInt(arguments.Positionals[2]);
        return Edit(context, arguments, "Remove Condition", data => AnimatorControllerEdit.RemoveCondition(data, owner(data), index, condition));
    }

    private static JsonNode Edit(
        CliContext context, CliArguments arguments, string name, Func<AnimatorControllerData, AnimatorControllerData> change)
    {
        return Edit(context, arguments, name, (_, data) => change(data));
    }

    // 読んで、変えて、書き込む先（--out があればそこ）に書く。変える途中で例外なら書かない。
    internal static JsonNode Edit(CliContext context, CliArguments arguments, string name,
        Func<AnimatorControllerDocument, AnimatorControllerData, AnimatorControllerData> change)
    {
        var source = Source(context, arguments);
        var document = Load(source, context.OutputPath(source));
        AnimatorControllerCommands.Set(document, name, data => change(document, data)).Do();
        document.Save();
        return ControllerJson(context, document.Data);
    }

    private static string Source(CliContext context, CliArguments arguments)
    {
        return context.Resolve(arguments.Positionals[0]);
    }

    // 文書のパスを書き込む先にして、Save がそこへ書くようにする。
    private static AnimatorControllerDocument Load(string source, string target)
    {
        return File.Exists(source)
            ? AnimatorControllerSerializer.Read(File.ReadAllText(source), target)
            : throw new CliException($"ファイルが無い: {source}");
    }

    private static Func<AnimatorControllerData, TransitionOwner> Owner(CliArguments arguments)
    {
        var from = arguments.Get("from");
        var any = arguments.Has("any");
        var entry = arguments.Has("entry");
        if ((from is not null ? 1 : 0) + (any ? 1 : 0) + (entry ? 1 : 0) != 1)
        {
            throw new CliUsageException("遷移の持ち主は --from <状態>、--any、--entry のどれか 1 つにする");
        }
        return data => any ? TransitionOwner.AnyState : entry ? TransitionOwner.Entry : TransitionOwner.State(StateId(data, from!));
    }

    internal static long StateId(AnimatorControllerData data, string name)
    {
        return AnimatorControllerEdit.FindState(data, name).FileId;
    }

    // Enum.Parse は番号も受けるので、先に名前と比べる。
    internal static T ParseName<T>(string text)
        where T : struct, Enum
    {
        var names = Enum.GetNames<T>();
        return names.Contains(text, StringComparer.Ordinal)
            ? Enum.Parse<T>(text)
            : throw new CliException($"{string.Join("、", names)} のどれかでない: {text}");
    }

    private static AnimatorParameterData WithDefault(AnimatorParameterData parameter, string value)
    {
        return parameter.Type switch
        {
            AnimatorParameterType.Float => parameter with { DefaultFloat = InputVerbs.ParseFloat(value) },
            AnimatorParameterType.Int => parameter with { DefaultInt = InputVerbs.ParseInt(value) },
            _ => parameter with { DefaultBool = InputVerbs.ParseBool(value) },
        };
    }

    // .vrma は 1 つのファイルが 1 つの Motion なので、ファイルの中の番号は 0、種類は取り込んだアセットの 3 にする。
    internal static AnimatorMotionReference ParseMotion(CliContext context, string text)
    {
        var path = AssetVerbs.Relative(context, text);
        if (!path.EndsWith(MotionExtension, StringComparison.OrdinalIgnoreCase))
        {
            throw new CliException($"{MotionExtension} でない: {text}");
        }
        return AssetVerbs.RequireDatabase(context).TryGetGuid(path, out var guid)
            ? new AnimatorMotionReference(0, guid.ToString(), 3)
            : throw new CliException($"アセットが無い: {text}");
    }

    private static JsonObject ControllerJson(CliContext context, AnimatorControllerData data)
    {
        return new JsonObject
        {
            ["parameters"] = Array(data.Parameters, (parameter, _) => new JsonObject
            {
                ["name"] = parameter.Name,
                ["type"] = parameter.Type.ToString(),
                ["default"] = parameter.Type switch
                {
                    AnimatorParameterType.Float => parameter.DefaultFloat,
                    AnimatorParameterType.Int => parameter.DefaultInt,
                    _ => (JsonNode)parameter.DefaultBool,
                },
            }),
            ["defaultState"] = StateName(data, data.DefaultState),
            ["states"] = Array(data.States, (state, _) => BlendTreeVerbs.WithTree(context, data, state.Motion, [], new JsonObject
            {
                ["name"] = state.Name,
                ["motion"] = MotionText(context, state.Motion, $"状態 {state.Name}"),
                ["speed"] = state.Speed,
                ["speedParameter"] = state.SpeedParameter,
                ["loop"] = state.Loop,
                ["x"] = state.Position.X,
                ["y"] = state.Position.Y,
                ["transitions"] = TransitionsJson(data, state.Transitions),
            })),
            ["anyStateTransitions"] = TransitionsJson(data, data.AnyStateTransitions),
            ["entryTransitions"] = Array(data.EntryTransitions, (transition, index) => new JsonObject
            {
                ["index"] = index,
                ["destination"] = StateName(data, transition.Destination),
                ["conditions"] = ConditionsJson(transition.Conditions),
            }),
        };
    }

    private static JsonArray TransitionsJson(AnimatorControllerData data, IReadOnlyList<AnimatorTransitionData> transitions)
    {
        return Array(transitions, (transition, index) => new JsonObject
        {
            ["index"] = index,
            ["destination"] = StateName(data, transition.Destination),
            ["exit"] = transition.Destination is null,
            ["hasExitTime"] = transition.HasExitTime,
            ["exitTime"] = transition.ExitTime,
            ["fixedDuration"] = transition.HasFixedDuration,
            ["duration"] = transition.Duration,
            ["offset"] = transition.Offset,
            ["interruptionSource"] = transition.InterruptionSource.ToString(),
            ["orderedInterruption"] = transition.OrderedInterruption,
            ["canTransitionToSelf"] = transition.CanTransitionToSelf,
            ["conditions"] = ConditionsJson(transition.Conditions),
        });
    }

    private static JsonArray ConditionsJson(IReadOnlyList<AnimatorConditionData> conditions)
    {
        return Array(conditions, (condition, index) => new JsonObject
        {
            ["index"] = index,
            ["parameter"] = condition.Parameter,
            ["mode"] = condition.Mode.ToString(),
            ["threshold"] = condition.Threshold,
        });
    }

    internal static JsonArray Array<T>(IReadOnlyList<T> items, Func<T, int, JsonObject> json)
    {
        return new JsonArray([.. items.Select(json)]);
    }

    private static string? StateName(AnimatorControllerData data, long? fileId)
    {
        return data.States.FirstOrDefault(state => state.FileId == fileId)?.Name;
    }

    /// <param name="owner">資産の表に無いときの警告に出す、持ち主の名前。</param>
    internal static string? MotionText(CliContext context, AnimatorMotionReference? reference, string owner)
    {
        if (reference is not { } motion)
        {
            return null;
        }
        if (motion.Guid.Length == 0)
        {
            return "BlendTree";
        }
        if (context.Database is { } database && AssetGuid.TryParse(motion.Guid, out var guid) && database.TryGetPath(guid, out var path))
        {
            return path;
        }
        context.Warn($"{owner} の Motion が資産の表に無い: {motion.Guid}");
        return motion.Guid;
    }
}
