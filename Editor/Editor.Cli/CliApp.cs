using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Scene;

namespace SDEngine.Editor.Cli;

/// <summary>コマンドの入口。グループと動詞の表で振り分け、終了コードを返す（0 成功、1 操作の失敗、2 使い方の誤り）。</summary>
public static class CliApp
{
    /// <summary>1 つの動詞。</summary>
    /// <param name="Arguments">使い方に出す位置の引数の形。</param>
    /// <param name="Required">必ず要る位置の引数の数。</param>
    /// <param name="Options">共通のほかに使えるオプション（名前から、値を取るか）。</param>
    private sealed record Verb(string Arguments, int Required, IReadOnlyDictionary<string, bool> Options, Func<CliContext, CliArguments, JsonNode> Run);

    private static readonly Dictionary<string, bool> s_noOptions = [];

    // グループを書かないときはシーンの操作（キーは空文字）。ほかの要件が動詞を足す。
    private static readonly Dictionary<string, Dictionary<string, Verb>> s_groups = new(StringComparer.Ordinal)
    {
        [""] = new(StringComparer.Ordinal)
        {
            ["save"] = new("<scene>", 1, s_noOptions, SceneVerbs.Save),
            ["check"] = new("<scene>", 1, s_noOptions, SceneVerbs.Check),
            ["list"] = new("<scene>", 1, new Dictionary<string, bool> { ["entity"] = true }, SceneVerbs.List),
            ["create"] = new("<scene> [<template>]", 1,
                new Dictionary<string, bool> { ["parent"] = true, ["name"] = true, ["position"] = true }, SceneVerbs.Create),
            ["delete"] = new("<scene> <id>...", 2, s_noOptions, SceneVerbs.Delete),
            ["duplicate"] = new("<scene> <id>...", 2, s_noOptions, SceneVerbs.Duplicate),
            ["reparent"] = new("<scene> <id> <parent-id|root>", 3, new Dictionary<string, bool> { ["index"] = true }, SceneVerbs.Reparent),
            ["rename"] = new("<scene> <id> <name>", 3, s_noOptions, SceneVerbs.Rename),
            ["add-component"] = new("<scene> <id> <type>", 3, s_noOptions, SceneVerbs.AddComponent),
            ["remove-component"] = new("<scene> <id> <type>", 3, s_noOptions, SceneVerbs.RemoveComponent),
            ["set-field"] = new("<scene> <id> <type>.<field>[.<index>] <json>", 4, s_noOptions, SceneVerbs.SetField),
            ["validate"] = new("<scene>", 1, s_noOptions, ValidateVerbs.Validate),
            ["schema"] = new("[<type>]", 0, s_noOptions, SchemaVerbs.Show),
            ["render"] = new("<scene> --out <png>", 1,
                new Dictionary<string, bool> { ["resolution"] = true, ["frames"] = true }, RenderVerbs.Render),
        },
        ["prefab"] = new(StringComparer.Ordinal)
        {
            ["create"] = new("<scene> <id> <folder>", 3, new Dictionary<string, bool> { ["variant"] = false }, PrefabVerbs.Create),
            ["variant"] = new("<prefab>", 1, s_noOptions, PrefabVerbs.Variant),
            ["place"] = new("<scene> <prefab>", 2, new Dictionary<string, bool> { ["parent"] = true, ["position"] = true }, PrefabVerbs.Place),
            ["overrides"] = new("<scene> <id>", 2, s_noOptions, PrefabVerbs.Overrides),
            ["apply"] = new("<scene> <id>", 2, new Dictionary<string, bool>
            {
                ["component"] = true, ["field"] = true, ["added"] = false, ["to"] = true,
            }, PrefabVerbs.Apply),
            ["revert"] = new("<scene> <id>", 2, new Dictionary<string, bool>
            {
                ["component"] = true, ["field"] = true, ["added"] = false,
            }, PrefabVerbs.Revert),
            ["unpack"] = new("<scene> <id>", 2, new Dictionary<string, bool> { ["completely"] = false }, PrefabVerbs.Unpack),
            ["list"] = new("", 0, s_noOptions, PrefabVerbs.List),
        },
        ["material"] = new(StringComparer.Ordinal)
        {
            ["list"] = new("<material>", 1, s_noOptions, MaterialVerbs.List),
            ["set"] = new("<material> <name> <value>", 3, s_noOptions, MaterialVerbs.Set),
        },
        ["volume"] = new(StringComparer.Ordinal)
        {
            ["list"] = new("<profile>", 1, s_noOptions, VolumeVerbs.List),
            ["add"] = new("<profile> <type>", 2, s_noOptions, VolumeVerbs.Add),
            ["remove"] = new("<profile> <type>", 2, s_noOptions, VolumeVerbs.Remove),
            ["set"] = new("<profile> <type>.<parameter> <value>", 3, s_noOptions, VolumeVerbs.Set),
            ["override"] = new("<profile> <type>.<parameter> true|false", 3, s_noOptions, VolumeVerbs.Override),
            ["active"] = new("<profile> <type> true|false", 3, s_noOptions, VolumeVerbs.Active),
        },
        ["rpasset"] = new(StringComparer.Ordinal)
        {
            ["list"] = new("<asset>", 1, s_noOptions, RpAssetVerbs.List),
            ["set"] = new("<asset> <name> <value>", 3, s_noOptions, RpAssetVerbs.Set),
        },
        ["asset"] = new(StringComparer.Ordinal)
        {
            ["create"] = new("scene|volume|material <folder>", 2, new Dictionary<string, bool> { ["name"] = true }, AssetVerbs.Create),
            ["rename"] = new("<path> <new-name>", 2, s_noOptions, AssetVerbs.Rename),
            ["move"] = new("<path> <folder>", 2, s_noOptions, AssetVerbs.Move),
            ["duplicate"] = new("<path>", 1, s_noOptions, AssetVerbs.Duplicate),
            ["delete"] = new("<path>", 1, s_noOptions, AssetVerbs.Delete),
            ["guid"] = new("<path>", 1, s_noOptions, AssetVerbs.Guid),
            ["path"] = new("<guid>", 1, s_noOptions, AssetVerbs.PathOf),
            ["list"] = new("[<folder>]", 0, new Dictionary<string, bool> { ["kind"] = true }, AssetVerbs.List),
        },
    };

    public static int Run(string[] args, TextWriter output, TextWriter error)
    {
        if (args.Length == 0 || args[0] == "help")
        {
            output.Write(Usage());
            return 0;
        }
        try
        {
            var (verb, rest) = Find(args);
            var arguments = CliArguments.Parse(rest, verb.Options);
            if (arguments.Positionals.Count < verb.Required)
            {
                throw new CliUsageException($"引数が足りない（{verb.Required} 個要る）");
            }
            var context = new CliContext(arguments) { Warn = message => error.Write(OneLine(message) + "\n") };
            CliContext.WriteJson(output, verb.Run(context, arguments));
            return 0;
        }
        catch (CliUsageException e)
        {
            error.Write($"{e.Message}\n{Usage()}");
            return 2;
        }
        catch (Exception e) when (e is CliException or IOException or UnauthorizedAccessException
            or SceneYamlException or SceneMigrationException or JsonException or MaterialException
            // 次の 3 つは Volume Profile の文書が投げる（読めない、型情報と合わない値、無いオーバーライドかパラメータ）。
            or VolumeProfileException or ArgumentException or KeyNotFoundException
            or RenderPipelineAssetException)
        {
            error.Write(OneLine(e.Message) + "\n");
            return 1;
        }
    }

    private static (Verb Verb, IEnumerable<string> Remaining) Find(string[] args)
    {
        var first = args[0];
        if (s_groups.TryGetValue(first, out var group) && first.Length > 0)
        {
            if (args.Length < 2)
            {
                throw new CliUsageException($"動詞が無い: {first}");
            }
            return group.TryGetValue(args[1], out var verb)
                ? (verb, args.Skip(2))
                : throw new CliUsageException($"知らない動詞: {first} {args[1]}");
        }
        return s_groups[""].TryGetValue(first, out var sceneVerb)
            ? (sceneVerb, args.Skip(1))
            : throw new CliUsageException($"知らない動詞かグループ: {first}");
    }

    private static string OneLine(string message) => message.ReplaceLineEndings(" ");

    private static string Usage()
    {
        var text = new StringBuilder();
        text.Append("Editor.Cli [<group>] <verb> [args...] [--project <folder>] [--out <file>]\n");
        text.Append("  --project  project folder (has Assets/). Default: current folder\n");
        text.Append("  --out      write the result here and leave the source file unchanged\n");
        text.Append("             (render: the PNG to write. Required)\n");
        foreach (var (groupName, verbs) in s_groups)
        {
            foreach (var (name, verb) in verbs)
            {
                var prefix = groupName.Length > 0 ? groupName + " " : "";
                var options = string.Concat(verb.Options.Select(o => o.Value ? $" [--{o.Key} <value>]" : $" [--{o.Key}]"));
                text.Append($"  {prefix}{name} {verb.Arguments}{options}\n");
            }
        }
        text.Append("  help\n");
        return text.ToString();
    }
}
