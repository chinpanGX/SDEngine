using System.Globalization;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Cli;

/// <summary>
/// 書き出すシーンの一覧の操作（<c>buildscene</c> のグループ）。読み書きはエディタと同じ <see cref="EditorBuildSettingsDocument"/> と
/// <see cref="EditorBuildSettingsCommands"/> で行う。<c>&lt;row&gt;</c> は、オフの行も数えた 0 からの行の番号。
/// どの動詞も、操作のあとの一覧を返す。
/// </summary>
public static class BuildSceneVerbs
{
    /// <summary><c>buildscene list</c>: 一覧を返す。</summary>
    public static JsonNode List(CliContext context, CliArguments arguments)
    {
        var database = AssetVerbs.RequireDatabase(context);
        return ScenesJson(EditorBuildSettingsSerializer.ReadFile(RequireAsset(context), database), database);
    }

    /// <summary><c>buildscene add &lt;scene&gt;</c>: 最後にオンの行を足す。アセットが無ければ作る。</summary>
    public static JsonNode Add(CliContext context, CliArguments arguments)
    {
        var database = AssetVerbs.RequireDatabase(context);
        var path = AssetVerbs.Relative(context, arguments.Positionals[0]);
        if (AssetTypeResolver.Resolve(path) != AssetTypeResolver.Scene || !database.TryGetGuid(path, out var guid))
        {
            throw new CliException($"シーンが資産の表に無い: {path}");
        }
        var source = context.Resolve(EditorBuildSettingsSerializer.AssetPath);
        var target = context.OutputPath(source);
        if (!File.Exists(source))
        {
            if (target != source)
            {
                // --out のときは、元のアセットを作らない。
                return Save(new EditorBuildSettingsDocument(target, null, database), database, d => EditorBuildSettingsCommands.Add(d, path, guid));
            }
            new AssetFactory(database, context.Schema).Create(AssetKind.EditorBuildSettings, RenderPipelineAssetLocator.SettingsFolder);
        }
        return Edit(context, document => EditorBuildSettingsCommands.Add(document, path, guid));
    }

    /// <summary><c>buildscene remove &lt;row&gt;</c>: 行を消す。</summary>
    public static JsonNode Remove(CliContext context, CliArguments arguments)
    {
        return Edit(context, document => EditorBuildSettingsCommands.Remove(document, ParseRow(document, arguments.Positionals[0])));
    }

    /// <summary><c>buildscene move &lt;row&gt; &lt;new-row&gt;</c>: 行を抜き、<c>new-row</c> 番目に入れる。</summary>
    public static JsonNode Move(CliContext context, CliArguments arguments)
    {
        return Edit(context, document => EditorBuildSettingsCommands.Move(
            document, ParseRow(document, arguments.Positionals[0]), ParseRow(document, arguments.Positionals[1])));
    }

    /// <summary><c>buildscene enable &lt;row&gt; &lt;enabled&gt;</c>: 行をオンかオフにする。</summary>
    public static JsonNode Enable(CliContext context, CliArguments arguments)
    {
        var enabled = arguments.Positionals[1] switch
        {
            "true" => true,
            "false" => false,
            var text => throw new CliException($"true か false でない: {text}"),
        };
        return Edit(context, document => EditorBuildSettingsCommands.SetEnabled(document, ParseRow(document, arguments.Positionals[0]), enabled));
    }

    private static string RequireAsset(CliContext context)
    {
        var path = context.Resolve(EditorBuildSettingsSerializer.AssetPath);
        return File.Exists(path) ? path : throw new CliException($"ファイルが無い: {EditorBuildSettingsSerializer.AssetPath}");
    }

    private static JsonObject Edit(CliContext context, Func<EditorBuildSettingsDocument, IUndoableCommand> change)
    {
        var database = AssetVerbs.RequireDatabase(context);
        var source = RequireAsset(context);
        // 書き込む先（--out があればそこ）のパスを持つ文書として読み、そこへ Save する。
        return Save(EditorBuildSettingsSerializer.Read(File.ReadAllText(source), context.OutputPath(source), database), database, change);
    }

    private static JsonObject Save(
        EditorBuildSettingsDocument document, AssetDatabase database, Func<EditorBuildSettingsDocument, IUndoableCommand> change)
    {
        change(document).Do();
        document.Save();
        return ScenesJson(document, database);
    }

    private static int ParseRow(EditorBuildSettingsDocument document, string text)
    {
        var count = document.Scenes.Count;
        return int.TryParse(text, NumberStyles.None, CultureInfo.InvariantCulture, out var row) && row < count
            ? row
            : throw new CliException($"無い行の番号: {text}（行は {count} 個）");
    }

    private static JsonObject ScenesJson(EditorBuildSettingsDocument document, AssetDatabase database)
    {
        var scenes = document.Scenes.Select((scene, row) => new JsonObject
        {
            ["row"] = row,
            ["buildIndex"] = document.BuildIndexOf(row),
            ["enabled"] = scene.Enabled,
            ["path"] = scene.Path,
            ["guid"] = scene.Guid.ToString(),
            ["missing"] = !File.Exists(database.FullPath(scene.Path)),
        });
        return new JsonObject { ["scenes"] = new JsonArray([.. scenes]) };
    }
}
