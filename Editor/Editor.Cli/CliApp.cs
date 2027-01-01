using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Scene;

namespace SDEngine.Editor.Cli;

/// <summary>コマンドの入口。グループと動詞の表で振り分け、終了コードを返す（0 成功、1 操作の失敗、2 使い方の誤り）。</summary>
public static partial class CliApp
{
    /// <summary>1 つの動詞。</summary>
    /// <param name="Summary">help --json に出す 1 行の説明。</param>
    /// <param name="Arguments">使い方に出す位置の引数の形。</param>
    /// <param name="Required">必ず要る位置の引数の数。</param>
    /// <param name="Options">共通のほかに使えるオプション（名前から、値を取るか）。</param>
    private sealed record Verb(string Summary, string Arguments, int Required, IReadOnlyDictionary<string, bool> Options, Func<CliContext, CliArguments, JsonNode> Run);

    private static readonly Dictionary<string, bool> s_noOptions = [];

    // 遷移の持ち主を選ぶオプション。
    private static readonly Dictionary<string, bool> s_ownerOptions = new() { ["from"] = true, ["any"] = false, ["entry"] = false };
    private static readonly Dictionary<string, bool> s_treeOptions = new() { ["tree"] = true };

    // グループを書かないときはシーンの操作（キーは空文字）。ほかの要件が動詞を足す。
    private static readonly Dictionary<string, Dictionary<string, Verb>> s_groups = new(StringComparer.Ordinal)
    {
        [""] = new(StringComparer.Ordinal)
        {
            ["save"] = new("Load and save the scene in the current format", "<scene>", 1, s_noOptions, SceneVerbs.Save),
            ["check"] = new("Report whether the scene loads and saves back to the same bytes", "<scene>", 1, s_noOptions, SceneVerbs.Check),
            ["list"] = new("List the entities of the scene, or one entity with --entity", "<scene>", 1, new Dictionary<string, bool> { ["entity"] = true }, SceneVerbs.List),
            ["create"] = new("Create an entity, optionally from a creation menu template", "<scene> [<template>]", 1,
                new Dictionary<string, bool> { ["parent"] = true, ["name"] = true, ["position"] = true }, SceneVerbs.Create),
            ["delete"] = new("Delete entities and their children", "<scene> <id>...", 2, s_noOptions, SceneVerbs.Delete),
            ["duplicate"] = new("Duplicate entities and their children", "<scene> <id>...", 2, s_noOptions, SceneVerbs.Duplicate),
            ["reparent"] = new("Move an entity under another parent, or to the root", "<scene> <id> <parent-id|root>", 3, new Dictionary<string, bool> { ["index"] = true }, SceneVerbs.Reparent),
            ["rename"] = new("Rename an entity", "<scene> <id> <name>", 3, s_noOptions, SceneVerbs.Rename),
            ["add-component"] = new("Add a component to an entity", "<scene> <id> <type>", 3, s_noOptions, SceneVerbs.AddComponent),
            ["remove-component"] = new("Remove a component from an entity", "<scene> <id> <type>", 3, s_noOptions, SceneVerbs.RemoveComponent),
            ["set-field"] = new("Set a component field to a JSON value", "<scene> <id> <type>.<field>[.<index>] <json>", 4, s_noOptions, SceneVerbs.SetField),
            ["validate"] = new("Report missing assets, missing prefabs and no active camera", "<scene>", 1, s_noOptions, ValidateVerbs.Validate),
            ["schema"] = new("Show the component types and their fields", "[<type>]", 0, s_noOptions, SchemaVerbs.Show),
            ["render"] = new("Render the scene headless to a PNG (--out is required)", "<scene> --out <png>", 1,
                new Dictionary<string, bool> { ["resolution"] = true, ["frames"] = true }, RenderVerbs.Render),
        },
        ["prefab"] = new(StringComparer.Ordinal)
        {
            ["create"] = new("Make a prefab from an entity and link the entity to it", "<scene> <id> <folder>", 3, new Dictionary<string, bool> { ["variant"] = false }, PrefabVerbs.Create),
            ["variant"] = new("Create a prefab variant of a prefab", "<prefab>", 1, s_noOptions, PrefabVerbs.Variant),
            ["place"] = new("Place a prefab instance in the scene", "<scene> <prefab>", 2, new Dictionary<string, bool> { ["parent"] = true, ["position"] = true }, PrefabVerbs.Place),
            ["overrides"] = new("List the overrides of a prefab instance", "<scene> <id>", 2, s_noOptions, PrefabVerbs.Overrides),
            ["apply"] = new("Apply overrides of a prefab instance to the prefab", "<scene> <id>", 2, new Dictionary<string, bool>
            {
                ["component"] = true, ["field"] = true, ["added"] = false, ["to"] = true,
            }, PrefabVerbs.Apply),
            ["revert"] = new("Revert overrides of a prefab instance", "<scene> <id>", 2, new Dictionary<string, bool>
            {
                ["component"] = true, ["field"] = true, ["added"] = false,
            }, PrefabVerbs.Revert),
            ["unpack"] = new("Unpack a prefab instance into plain entities", "<scene> <id>", 2, new Dictionary<string, bool> { ["completely"] = false }, PrefabVerbs.Unpack),
            ["list"] = new("List the prefabs in the project", "", 0, s_noOptions, PrefabVerbs.List),
        },
        ["material"] = new(StringComparer.Ordinal)
        {
            ["list"] = new("List the properties of a material", "<material>", 1, s_noOptions, MaterialVerbs.List),
            ["set"] = new("Set a material property", "<material> <name> <value>", 3, s_noOptions, MaterialVerbs.Set),
        },
        ["volume"] = new(StringComparer.Ordinal)
        {
            ["list"] = new("List the overrides and parameters of a volume profile", "<profile>", 1, s_noOptions, VolumeVerbs.List),
            ["add"] = new("Add an override type to a volume profile", "<profile> <type>", 2, s_noOptions, VolumeVerbs.Add),
            ["remove"] = new("Remove an override type from a volume profile", "<profile> <type>", 2, s_noOptions, VolumeVerbs.Remove),
            ["set"] = new("Set a parameter value of a volume profile", "<profile> <type>.<parameter> <value>", 3, s_noOptions, VolumeVerbs.Set),
            ["override"] = new("Turn the override flag of a parameter on or off", "<profile> <type>.<parameter> true|false", 3, s_noOptions, VolumeVerbs.Override),
            ["active"] = new("Turn an override type on or off", "<profile> <type> true|false", 3, s_noOptions, VolumeVerbs.Active),
        },
        ["rpasset"] = new(StringComparer.Ordinal)
        {
            ["list"] = new("List the settings of a render pipeline asset", "<asset>", 1, s_noOptions, RpAssetVerbs.List),
            ["set"] = new("Set a render pipeline asset setting", "<asset> <name> <value>", 3, s_noOptions, RpAssetVerbs.Set),
        },
        ["asset"] = new(StringComparer.Ordinal)
        {
            ["create"] = new("Create a new asset with its .meta (component and system require --name)", "scene|volume|material|component|system <folder>", 2, new Dictionary<string, bool> { ["name"] = true }, AssetVerbs.Create),
            ["rename"] = new("Rename an asset and its .meta", "<path> <new-name>", 2, s_noOptions, AssetVerbs.Rename),
            ["move"] = new("Move an asset and its .meta to a folder", "<path> <folder>", 2, s_noOptions, AssetVerbs.Move),
            ["duplicate"] = new("Duplicate an asset with a new GUID", "<path>", 1, s_noOptions, AssetVerbs.Duplicate),
            ["delete"] = new("Delete an asset and its .meta", "<path>", 1, s_noOptions, AssetVerbs.Delete),
            ["guid"] = new("Show the GUID of an asset", "<path>", 1, s_noOptions, AssetVerbs.Guid),
            ["path"] = new("Show the path of an asset GUID", "<guid>", 1, s_noOptions, AssetVerbs.PathOf),
            ["list"] = new("List the assets, optionally in a folder or of a kind", "[<folder>]", 0, new Dictionary<string, bool> { ["kind"] = true }, AssetVerbs.List),
        },
        ["script"] = new(StringComparer.Ordinal)
        {
            ["build"] = new("Build the C++ scripts under Assets/ without the editor", "", 0, s_noOptions, ScriptVerbs.Build),
        },
        ["test"] = new(StringComparer.Ordinal)
        {
            ["edit"] = new("Build the scripts and run the EditMode tests of the project", "", 0, new Dictionary<string, bool> { ["filter"] = true }, TestVerbs.Edit),
            ["play"] = new("Build the scripts and run the PlayMode tests of the project", "", 0, new Dictionary<string, bool> { ["filter"] = true }, TestVerbs.Play),
        },
        ["build"] = new(StringComparer.Ordinal)
        {
            ["player"] = new("Build the game into a folder: Runtime.exe, script DLLs, Assets and player.json (--out is required)",
                "[<scene>] --out <folder>", 0, s_noOptions, BuildVerbs.Player),
        },
        ["editor"] = new(StringComparer.Ordinal)
        {
            ["open"] = new("Start the editor without waiting for it to exit, unless it is already running", "", 0, s_noOptions, EditorVerbs.Open),
        },
        ["buildscene"] = new(StringComparer.Ordinal)
        {
            ["list"] = new("List the scenes in build (row counts disabled scenes too; buildIndex is null for them)", "", 0, s_noOptions, BuildSceneVerbs.List),
            ["add"] = new("Add a scene to the end, enabled. Creates Assets/Settings/EditorBuildSettings.asset if missing", "<scene>", 1, s_noOptions, BuildSceneVerbs.Add),
            ["remove"] = new("Remove a row from the scenes in build", "<row>", 1, s_noOptions, BuildSceneVerbs.Remove),
            ["move"] = new("Take a row out and insert it at the new row", "<row> <new-row>", 2, s_noOptions, BuildSceneVerbs.Move),
            ["enable"] = new("Enable or disable a row (true or false)", "<row> <enabled>", 2, s_noOptions, BuildSceneVerbs.Enable),
        },
        ["input"] = new(StringComparer.Ordinal)
        {
            ["create"] = new("Create the input settings asset with its .meta (always Assets/Settings/InputManager.asset)", "<folder>", 1, s_noOptions, InputVerbs.Create),
            ["list"] = new("List the axes of the input settings", "[<asset>]", 0, s_noOptions, InputVerbs.List),
            ["set"] = new("Set a field of an axis (YAML field name)", "[<asset>] <axis-index>.<field> <value>", 2, s_noOptions, InputVerbs.Set),
            ["add"] = new("Add an empty axis at the end", "[<asset>]", 0, new Dictionary<string, bool> { ["name"] = true }, InputVerbs.Add),
            ["remove"] = new("Remove an axis", "[<asset>] <axis-index>", 1, s_noOptions, InputVerbs.Remove),
        },
        ["projectsettings"] = new(StringComparer.Ordinal)
        {
            ["create"] = new("Create the project settings asset (company name, product name, version) with its .meta (always Assets/Settings/ProjectSettings.asset)",
                "<folder>", 1, s_noOptions, ProjectSettingsVerbs.Create),
            ["list"] = new("List the company name, the product name and the version", "[<asset>]", 0, s_noOptions, ProjectSettingsVerbs.List),
            ["set"] = new("Set a project setting. field: companyName, productName or bundleVersion. An empty value writes the default",
                "[<asset>] <field> <value>", 2, s_noOptions, ProjectSettingsVerbs.Set),
        },
        ["animator"] = new(StringComparer.Ordinal)
        {
            ["create"] = new("Create an empty Animator Controller (.controller) with its .meta in a folder",
                "<folder>", 1, new Dictionary<string, bool> { ["name"] = true }, AnimatorVerbs.Create),
            ["list"] = new("List the parameters, the states, the transitions and the conditions of an Animator Controller",
                "<asset>", 1, s_noOptions, AnimatorVerbs.List),
            ["add-parameter"] = new("Add a parameter at the end. type: Float, Int, Bool or Trigger",
                "<asset> <name> <type>", 3, new Dictionary<string, bool> { ["default"] = true }, AnimatorVerbs.AddParameter),
            ["remove-parameter"] = new("Remove a parameter. Fails if a condition or a state speed uses it",
                "<asset> <name>", 2, s_noOptions, AnimatorVerbs.RemoveParameter),
            ["set-parameter"] = new("Set the default value of a parameter: a number for Float and Int, true or false for Bool and Trigger",
                "<asset> <name> <value>", 3, s_noOptions, AnimatorVerbs.SetParameter),
            ["add-state"] = new("Add a state at the end. The first state becomes the default state",
                "<asset> <name>", 2, new Dictionary<string, bool> { ["motion"] = true, ["x"] = true, ["y"] = true }, AnimatorVerbs.AddState),
            ["remove-state"] = new("Remove a state and all transitions from it and to it",
                "<asset> <name>", 2, s_noOptions, AnimatorVerbs.RemoveState),
            ["set-state"] = new("Set a field of a state. field: name, motion (path of a .vrma asset), speed, speedParameter (a Float parameter), loop, x or y. An empty value clears motion and speedParameter",
                "<asset> <name> <field> <value>", 4, s_noOptions, AnimatorVerbs.SetState),
            ["set-default-state"] = new("Set the default state",
                "<asset> <name>", 2, s_noOptions, AnimatorVerbs.SetDefaultState),
            ["add-transition"] = new("Add a transition at the end of its owner. Give one owner (--from, --any or --entry) and one target (--destination or --exit). Entry cannot go to Exit",
                "<asset>", 1, new Dictionary<string, bool>(s_ownerOptions) { ["destination"] = true, ["exit"] = false }, AnimatorVerbs.AddTransition),
            ["remove-transition"] = new("Remove a transition. index: 0-based index in its owner. Give one owner (--from, --any or --entry)",
                "<asset> <index>", 2, s_ownerOptions, AnimatorVerbs.RemoveTransition),
            ["set-transition"] = new("Set a field of a transition. index: 0-based index in its owner. Give one owner (--from, --any or --entry). field: destination (state name, or empty for Exit), hasExitTime, exitTime, fixedDuration, duration, offset, interruptionSource (None, CurrentState, NextState, CurrentStateThenNextState or NextStateThenCurrentState), orderedInterruption or canTransitionToSelf (--any only). With --entry, only destination, and not Exit",
                "<asset> <index> <field> <value>", 4, s_ownerOptions, AnimatorVerbs.SetTransition),
            ["add-condition"] = new("Add a condition at the end of a transition. index: 0-based index of the transition in its owner. Give one owner (--from, --any or --entry). mode: Greater or Less for Float; Greater, Less, Equals or NotEqual for Int; If or IfNot for Bool; If for Trigger",
                "<asset> <index> <parameter> <mode>", 4, new Dictionary<string, bool>(s_ownerOptions) { ["threshold"] = true }, AnimatorVerbs.AddCondition),
            ["remove-condition"] = new("Remove a condition from a transition. index: 0-based index of the transition in its owner. condition: 0-based index of the condition. Give one owner (--from, --any or --entry)",
                "<asset> <index> <condition>", 3, s_ownerOptions, AnimatorVerbs.RemoveCondition),
        },
        ["blendtree"] = new(StringComparer.Ordinal)
        {
            ["create"] = new("Create a 1D blend tree as the motion of a state. Uses the first Float parameter, or adds the Float parameter Blend. Replaces the current motion",
                "<asset> <state>", 2, s_noOptions, BlendTreeVerbs.Create),
            ["set"] = new("Set a field of the blend tree of a state. field: name, type (Simple1D, SimpleDirectional2D, FreeformDirectional2D or FreeformCartesian2D), parameterX, parameterY (Float parameters) or automaticThresholds (true or false. Simple1D with two or more children only)",
                "<asset> <state> <field> <value>", 4, s_treeOptions, BlendTreeVerbs.Set),
            ["add-child"] = new("Add a child at the end of the blend tree of a state. Give --clip or --nested, or neither for an empty child",
                "<asset> <state>", 2, new Dictionary<string, bool>(s_treeOptions) { ["clip"] = true, ["nested"] = false }, BlendTreeVerbs.AddChild),
            ["remove-child"] = new("Remove a child from the blend tree of a state. index: 0-based index of the child",
                "<asset> <state> <index>", 3, s_treeOptions, BlendTreeVerbs.RemoveChild),
            ["move-child"] = new("Move a child of the blend tree of a state. index: 0-based index of the child. new-index: its 0-based index after the move. A Simple1D tree keeps the thresholds in place",
                "<asset> <state> <index> <new-index>", 4, s_treeOptions, BlendTreeVerbs.MoveChild),
            ["set-child"] = new("Set a field of a child of the blend tree of a state. index: 0-based index of the child. field: clip (path of a .vrma asset. An empty value clears it), threshold (only while automaticThresholds is false. Sorts the children), x, y or speed (0 becomes 0.01)",
                "<asset> <state> <index> <field> <value>", 5, s_treeOptions, BlendTreeVerbs.SetChild),
        },
    };

    public static int Run(string[] args, TextWriter output, TextWriter error)
    {
        if (args.Length == 0 || args[0] == "help")
        {
            // 文の使い方は人が読む。--json は同じ表を機械で読む形にする。
            output.Write(args.Contains("--json") ? HelpJson() : Usage());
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
            or RenderPipelineAssetException or InputManagerAssetException or EditorBuildSettingsException
            or ProjectSettingsException
            or AnimatorControllerException or AnimatorControllerEditException)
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
        text.Append("Editor.Cli [<group>] <verb> [args...] [--project <folder>] [--out <path>]\n");
        text.Append("  --project  project folder (has Assets/). Default: current folder\n");
        text.Append("  --out      write the result here and leave the source file unchanged\n");
        text.Append("             (render: the PNG to write. Required)\n");
        text.Append("             (build player: the folder to create. Must be missing or empty. Required)\n");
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
