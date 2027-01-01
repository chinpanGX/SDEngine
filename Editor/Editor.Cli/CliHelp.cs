using System.Text.Json.Nodes;

namespace SDEngine.Editor.Cli;

public static partial class CliApp
{
    // オプションの値の形と説明。動詞の表はオプションの名前だけを持ち、説明はここで引く（同じ名前は動詞をまたいで同じ意味）。
    private static readonly Dictionary<string, (string? Value, string Summary)> s_optionHelp = new(StringComparer.Ordinal)
    {
        ["project"] = ("<folder>", "Project folder (has Assets/). Default: current folder"),
        ["out"] = ("<path>", "Write the result here and leave the source file unchanged. render: the PNG to write (required). build player: the folder to create, which must be missing or empty (required)"),
        ["entity"] = ("<id>", "Show only this entity"),
        ["parent"] = ("<id>", "Parent entity of the new entity"),
        ["name"] = ("<name>", "Name of the new entity or asset"),
        ["position"] = ("<x,y,z>", "Local position of the new entity"),
        ["index"] = ("<index>", "Index among the new siblings"),
        ["resolution"] = ("<width>x<height>", "Image size. Default: 1280x720"),
        ["frames"] = ("<count>", "Frames to run before the capture. Default: 1"),
        ["filter"] = ("<regex>", "Run only the tests whose <assembly>.<test> name matches. Default: all tests"),
        ["variant"] = (null, "Make a prefab variant of the prefab the entity comes from"),
        ["component"] = ("<type>", "Only the overrides of this component"),
        ["field"] = ("<field>", "Only the override of this field"),
        ["added"] = (null, "Only the added components and entities"),
        ["to"] = ("<prefab>", "Prefab to apply to (a variant or its base)"),
        ["completely"] = (null, "Also unpack the nested prefab instances"),
        ["kind"] = ("<kind>", "Only the assets of this kind"),
        ["default"] = ("<value>", "Default value of the new parameter: a number for Float and Int, true or false for Bool and Trigger. Default: 0 or false"),
        ["motion"] = ("<path>", "Motion of the new state (path of a .vrma asset)"),
        ["x"] = ("<number>", "X position of the new state in the graph. Default: 300"),
        ["y"] = ("<number>", "Y position of the new state in the graph. Default: 100 times the number of states"),
        ["from"] = ("<state>", "Name of the state that owns the transition"),
        ["any"] = (null, "Any State owns the transition"),
        ["entry"] = (null, "Entry owns the transition"),
        ["destination"] = ("<state>", "Name of the state the transition goes to"),
        ["exit"] = (null, "The transition goes to Exit"),
        ["threshold"] = ("<number>", "Threshold of the condition. Default: 0"),
        ["tree"] = ("<path>", "Index path of a nested blend tree from the tree of the state (for example 1/0). Default: the tree of the state"),
        ["clip"] = ("<path>", "Motion of the new child (path of a .vrma asset)"),
        ["nested"] = (null, "Add an empty blend tree as the new child"),
    };

    private static string HelpJson()
    {
        var commands = new JsonArray();
        foreach (var (groupName, verbs) in s_groups)
        {
            foreach (var (name, verb) in verbs)
            {
                commands.Add(new JsonObject
                {
                    ["group"] = groupName.Length > 0 ? groupName : null,
                    ["verb"] = name,
                    ["summary"] = verb.Summary,
                    ["arguments"] = new JsonArray([.. ArgumentsJson(verb.Arguments)]),
                    ["options"] = new JsonArray([.. verb.Options.Select(o => OptionJson(o.Key, o.Value))]),
                });
            }
        }
        var help = new JsonObject
        {
            ["commands"] = commands,
            ["globalOptions"] = new JsonArray([.. CliArguments.CommonOptions.Select(o => OptionJson(o.Key, o.Value))]),
            ["exitCodes"] = new JsonObject
            {
                ["0"] = "Success. The result is JSON on standard output",
                ["1"] = "The operation failed. The message is on standard error and no file is changed",
                ["2"] = "Wrong usage (unknown verb, missing argument, unknown option)",
            },
        };
        using var text = new StringWriter();
        CliContext.WriteJson(text, help);
        return text.ToString();
    }

    // 使い方の文の形（"<scene> <id>..."、"[<folder>]"）から引数を読む。文と JSON を同じ表から作るため。
    // "--out <png>" はオプションなので引数にしない（共通のオプションに出す）。
    private static IEnumerable<JsonNode> ArgumentsJson(string arguments)
    {
        var words = arguments.Split(' ', StringSplitOptions.RemoveEmptyEntries);
        for (var i = 0; i < words.Length; i++)
        {
            var word = words[i];
            if (word.StartsWith("--", StringComparison.Ordinal))
            {
                i++;
                continue;
            }
            var optional = word.StartsWith('[') && word.EndsWith(']');
            if (optional)
            {
                word = word[1..^1];
            }
            var variadic = word.EndsWith("...", StringComparison.Ordinal);
            if (variadic)
            {
                word = word[..^3];
            }
            yield return new JsonObject
            {
                ["name"] = word.Replace("<", "", StringComparison.Ordinal).Replace(">", "", StringComparison.Ordinal),
                ["required"] = !optional,
                ["variadic"] = variadic,
            };
        }
    }

    private static JsonNode OptionJson(string name, bool takesValue)
    {
        var (value, summary) = s_optionHelp[name];
        return new JsonObject { ["name"] = name, ["value"] = takesValue ? value ?? "<value>" : null, ["summary"] = summary };
    }
}
