using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;

namespace SDEngine.Editor.Cli;

/// <summary>
/// Animator Controller の中の Blend Tree の操作（<c>blendtree</c> のグループ）。編集はエディタと同じ <see cref="BlendTreeEdit"/> で行う。
/// 木は、状態の名前と <c>--tree</c> で決める。どの動詞も、書いたあとの中身を <c>animator list</c> と同じ形で返す。
/// </summary>
public static class BlendTreeVerbs
{
    public static JsonNode Create(CliContext context, CliArguments arguments)
    {
        return AnimatorVerbs.Edit(context, arguments, "Create Blend Tree", (document, data) =>
            BlendTreeEdit.Create(data, AnimatorVerbs.StateId(data, arguments.Positionals[1]), document.NewFileId()));
    }

    public static JsonNode Set(CliContext context, CliArguments arguments)
    {
        var (field, value) = (arguments.Positionals[2], arguments.Positionals[3]);
        if (field == "automaticThresholds")
        {
            var isOn = InputVerbs.ParseBool(value);
            return Edit(context, arguments, (data, tree) => BlendTreeEdit.SetAutomaticThresholds(data, tree, isOn));
        }
        Func<BlendTreeData, BlendTreeData> change = field switch
        {
            "name" => tree => tree with { Name = value },
            "type" => tree => tree with { Type = AnimatorVerbs.ParseName<BlendTreeType>(value) },
            "parameterX" => tree => tree with { ParameterX = value },
            "parameterY" => tree => tree with { ParameterY = value },
            _ => throw new CliException($"name、type、parameterX、parameterY、automaticThresholds のどれかでない: {field}"),
        };
        return Edit(context, arguments, (data, tree) => BlendTreeEdit.SetTree(data, tree, change));
    }

    public static JsonNode AddChild(CliContext context, CliArguments arguments)
    {
        var clip = arguments.Get("clip");
        if (arguments.Has("nested"))
        {
            return clip is null
                ? AnimatorVerbs.Edit(context, arguments, "Add Blend Tree",
                    (document, data) => BlendTreeEdit.AddBlendTree(data, TreeId(data, arguments), document.NewFileId()))
                : throw new CliUsageException("--clip と --nested は、どちらか 1 つにする");
        }
        var motion = clip is null ? null : AnimatorVerbs.ParseMotion(context, clip);
        return Edit(context, arguments, (data, tree) => BlendTreeEdit.AddChild(data, tree, motion));
    }

    public static JsonNode RemoveChild(CliContext context, CliArguments arguments)
    {
        var index = InputVerbs.ParseInt(arguments.Positionals[2]);
        return Edit(context, arguments, (data, tree) => BlendTreeEdit.RemoveChild(data, tree, index));
    }

    public static JsonNode MoveChild(CliContext context, CliArguments arguments)
    {
        var from = InputVerbs.ParseInt(arguments.Positionals[2]);
        var to = InputVerbs.ParseInt(arguments.Positionals[3]);
        return Edit(context, arguments, (data, tree) => BlendTreeEdit.MoveChild(data, tree, from, to));
    }

    public static JsonNode SetChild(CliContext context, CliArguments arguments)
    {
        var index = InputVerbs.ParseInt(arguments.Positionals[2]);
        var (field, value) = (arguments.Positionals[3], arguments.Positionals[4]);
        if (field == "clip")
        {
            var motion = value.Length == 0 ? null : AnimatorVerbs.ParseMotion(context, value);
            return Change(child => child with { Motion = motion });
        }
        if (field is not ("threshold" or "x" or "y" or "speed"))
        {
            throw new CliException($"clip、threshold、x、y、speed のどれかでない: {field}");
        }
        var number = InputVerbs.ParseFloat(value);
        return field switch
        {
            "threshold" => Edit(context, arguments, (data, tree) => BlendTreeEdit.SetThreshold(data, tree, index, number).Data),
            "x" => Change(child => child with { Position = child.Position with { X = number } }),
            "y" => Change(child => child with { Position = child.Position with { Y = number } }),
            _ => Change(child => child with { Speed = number }),
        };

        JsonNode Change(Func<BlendTreeChildData, BlendTreeChildData> change)
        {
            return Edit(context, arguments, (data, tree) => BlendTreeEdit.SetChild(data, tree, index, change));
        }
    }

    /// <summary>
    /// 状態の Motion が木なら、<c>motion</c> の次に <c>blendTree</c> を足す。無い木、ほかの子がもう使っている木、
    /// JSON の入れ子の上限より深い木では、足さない。
    /// </summary>
    internal static JsonObject WithTree(CliContext context, AnimatorControllerData data, AnimatorMotionReference? motion, JsonObject state)
    {
        // 木 1 つで増える入れ子。blendTree、children、子の 3 つ。
        const int TreeDepth = 3;
        var openChildren = BlendTreeEdit.OpenChildren(data, motion);
        // 状態は、全体、states の中なので 3 段目。
        return Add(motion, state, 3);

        JsonObject Add(AnimatorMotionReference? motion, JsonObject json, int depth)
        {
            if (BlendTreeEdit.TreeOf(data, motion) is not { } tree)
            {
                return json;
            }
            if (depth + TreeDepth > CliContext.MaxJsonDepth)
            {
                context.Warn($"Blend Tree {tree.Name} は、入れ子が深すぎて出せない");
                return json;
            }
            json.Insert(json.IndexOf("motion") + 1, "blendTree", new JsonObject
            {
                ["name"] = tree.Name,
                ["type"] = tree.Type.ToString(),
                ["parameterX"] = tree.ParameterX,
                ["parameterY"] = tree.ParameterY,
                ["automaticThresholds"] = tree.AutomaticThresholds,
                ["children"] = AnimatorVerbs.Array(tree.Children, (child, index) =>
                {
                    var childJson = new JsonObject
                    {
                        ["index"] = index,
                        ["motion"] = AnimatorVerbs.MotionText(context, child.Motion, $"Blend Tree {tree.Name} の子 {index}"),
                        ["threshold"] = child.Threshold,
                        ["x"] = child.Position.X,
                        ["y"] = child.Position.Y,
                        ["speed"] = child.Speed,
                    };
                    return openChildren.Contains((tree.FileId, index)) ? Add(child.Motion, childJson, depth + TreeDepth) : childJson;
                }),
            });
            return json;
        }
    }

    private static JsonNode Edit(
        CliContext context, CliArguments arguments, Func<AnimatorControllerData, long, AnimatorControllerData> change)
    {
        return AnimatorVerbs.Edit(context, arguments, "Change Blend Tree", (_, data) => change(data, TreeId(data, arguments)));
    }

    // 状態の木から、--tree の番号の子の木を、順にたどる。
    private static long TreeId(AnimatorControllerData data, CliArguments arguments)
    {
        var state = AnimatorControllerEdit.FindState(data, arguments.Positionals[1]);
        var tree = BlendTreeEdit.TreeOf(data, state.Motion) ?? throw new CliException($"状態 {state.Name} の Motion は Blend Tree でない");
        foreach (var index in arguments.Get("tree")?.Split('/').Select(InputVerbs.ParseInt) ?? [])
        {
            tree = BlendTreeEdit.TreeOf(data, tree.Children.ElementAtOrDefault(index)?.Motion)
                ?? throw new CliException($"Blend Tree {tree.Name} の子 {index} は Blend Tree でない");
        }
        return tree.FileId;
    }
}
