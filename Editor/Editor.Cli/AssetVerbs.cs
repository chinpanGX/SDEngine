using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Project;

namespace SDEngine.Editor.Cli;

/// <summary>
/// アセットの操作（<c>asset</c> のグループ）。作成は Project の新規作成と同じ <see cref="AssetFactory"/>、名前の変更と移動は
/// <see cref="AssetDatabase"/>（<c>.meta</c> も動かし、GUID を変えない）で行う。パスはプロジェクトからの相対、「/」区切り。
/// </summary>
public static class AssetVerbs
{
    // 引数の種類の名前から、作るアセットの種類へ。
    private static readonly Dictionary<string, AssetKind> s_kinds = new(StringComparer.Ordinal)
    {
        ["scene"] = AssetKind.Scene,
        ["volume"] = AssetKind.VolumeProfile,
        ["material"] = AssetKind.Material,
        ["component"] = AssetKind.ScriptComponent,
        ["system"] = AssetKind.ScriptSystem,
    };

    /// <summary><c>asset create &lt;種類&gt; &lt;フォルダ&gt; [--name]</c>: 新規作成と同じ中身と <c>.meta</c> を作る。</summary>
    public static JsonNode Create(CliContext context, CliArguments arguments)
    {
        var kindName = arguments.Positionals[0];
        if (!s_kinds.TryGetValue(kindName, out var kind))
        {
            throw new CliException($"作れない種類: {kindName}（scene、volume、material、component、system のどれか）");
        }
        var name = arguments.Get("name");
        var folder = Relative(context, arguments.Positionals[1]);
        if (kind is AssetKind.ScriptComponent or AssetKind.ScriptSystem)
        {
            RequireFreeScriptName(context, kindName, kind, folder, name);
        }
        var created = new AssetFactory(RequireDatabase(context), context.Schema).Create(kind, folder, name);
        return AssetJson(created.Path, created.Guid);
    }

    // AssetFactory は名前が重なると番号を足すので、先に調べて失敗にする。資産の表を読むと .meta が増えるので、その前に呼ぶ。
    private static void RequireFreeScriptName(CliContext context, string kindName, AssetKind kind, string folder, string? name)
    {
        if (name is null)
        {
            throw new CliUsageException($"{kindName} には --name <名前> が要る");
        }
        var typeName = AssetNaming.ToCppIdentifier(name, NewAssetTemplates.NameOf(kind).Name);
        var taken = AssetNaming.TakenNames(context.Resolve(folder));
        foreach (var extension in new[] { NewAssetTemplates.ScriptHeaderExtension, NewAssetTemplates.ScriptSourceExtension })
        {
            if (taken.Contains(typeName + extension))
            {
                throw new CliException($"同じ名前のファイルがある: {folder}/{typeName}{extension}");
            }
        }
    }

    /// <summary><c>asset rename &lt;パス&gt; &lt;新しい名前&gt;</c>: 名前（拡張子を除く）を変える。</summary>
    public static JsonNode Rename(CliContext context, CliArguments arguments)
    {
        var database = RequireDatabase(context);
        return Relocated(context, database, database.Rename(Relative(context, arguments.Positionals[0]), arguments.Positionals[1]));
    }

    /// <summary><c>asset move &lt;パス&gt; &lt;フォルダ&gt;</c>: 別のフォルダへ動かす。</summary>
    public static JsonNode Move(CliContext context, CliArguments arguments)
    {
        var database = RequireDatabase(context);
        var path = Relative(context, arguments.Positionals[0]);
        return Relocated(context, database, database.Move(path, Relative(context, arguments.Positionals[1])));
    }

    /// <summary><c>asset duplicate &lt;パス&gt;</c>: 同じフォルダに中身の同じ複製を作り、新しい GUID の <c>.meta</c> を付ける。</summary>
    public static JsonNode Duplicate(CliContext context, CliArguments arguments)
    {
        var database = RequireDatabase(context);
        var source = RequireFile(context, arguments.Positionals[0]);
        // Editor.Core に複製の道が無いので、新規作成と同じ名前の規則でコピーし、Track で新しい .meta を作る。
        var folder = Path.GetDirectoryName(source)!;
        var extension = Path.GetExtension(source);
        var unique = AssetNaming.MakeUnique(folder, Path.GetFileNameWithoutExtension(source), extension);
        var target = Path.Combine(folder, unique + extension);
        File.Copy(source, target);
        var path = context.Display(target);
        database.Track(path);
        return AssetJson(path, database.TryGetGuid(path, out var guid) ? guid : null);
    }

    /// <summary><c>asset delete &lt;パス&gt;</c>: ファイルと <c>.meta</c> を消す。フォルダは消さない。参照は直さない。</summary>
    public static JsonNode Delete(CliContext context, CliArguments arguments)
    {
        var full = context.Resolve(arguments.Positionals[0]);
        if (Directory.Exists(full))
        {
            throw new CliException($"フォルダは消さない: {context.Display(full)}");
        }
        var source = RequireFile(context, arguments.Positionals[0]);
        File.Delete(source);
        File.Delete(source + MetaFile.MetaExtension);
        return new JsonObject { ["path"] = context.Display(source) };
    }

    /// <summary><c>asset guid &lt;パス&gt;</c>: パスから GUID を引く。</summary>
    public static JsonNode Guid(CliContext context, CliArguments arguments)
    {
        var path = Relative(context, arguments.Positionals[0]);
        return RequireDatabase(context).TryGetGuid(path, out var guid)
            ? AssetJson(path, guid)
            : throw new CliException($"資産の表に無い: {path}");
    }

    /// <summary><c>asset path &lt;GUID&gt;</c>: GUID からパスを引く。</summary>
    public static JsonNode PathOf(CliContext context, CliArguments arguments)
    {
        var text = arguments.Positionals[0];
        if (!AssetGuid.TryParse(text, out var guid))
        {
            throw new CliException($"GUID の形が違う: {text}");
        }
        return RequireDatabase(context).TryGetPath(guid, out var path)
            ? AssetJson(path, guid)
            : throw new CliException($"資産の表に無い GUID: {text}");
    }

    /// <summary><c>asset list [&lt;フォルダ&gt;] [--kind &lt;種類&gt;]</c>: アセットの一覧（パスの順）。種類は AssetTypeResolver の名前。</summary>
    public static JsonNode List(CliContext context, CliArguments arguments)
    {
        var database = RequireDatabase(context);
        var prefix = arguments.Positionals.Count > 0 ? Relative(context, arguments.Positionals[0]).TrimEnd('/') + "/" : "";
        var kindFilter = arguments.Get("kind");
        var assets = new JsonArray();
        foreach (var path in database.Paths.Order(StringComparer.Ordinal))
        {
            var kind = AssetTypeResolver.Resolve(path);
            if (!path.StartsWith(prefix, StringComparison.OrdinalIgnoreCase) || (kindFilter is not null && kind != kindFilter))
            {
                continue;
            }
            database.TryGetGuid(path, out var guid);
            assets.Add(new JsonObject { ["path"] = path, ["guid"] = guid.ToString(), ["kind"] = kind });
        }
        return new JsonObject { ["assets"] = assets };
    }

    internal static AssetDatabase RequireDatabase(CliContext context)
    {
        return context.Database ?? throw new CliException($"Assets/ が無い: {context.ProjectRoot}");
    }

    // 引数のパスを、資産の表のパスの形（プロジェクトからの相対、「/」区切り）にする。プロジェクトの外は失敗。
    internal static string Relative(CliContext context, string path)
    {
        var relative = context.Display(context.Resolve(path));
        return relative == ".." || relative.StartsWith("../", StringComparison.Ordinal) || Path.IsPathRooted(relative)
            ? throw new CliException($"プロジェクトの外のパス: {path}")
            : relative;
    }

    private static string RequireFile(CliContext context, string path)
    {
        var full = context.Resolve(Relative(context, path));
        return File.Exists(full) ? full : throw new CliException($"ファイルが無い: {path}");
    }

    private static JsonNode Relocated(CliContext context, AssetDatabase database, AssetOperationResult result)
    {
        if (!result.Succeeded)
        {
            throw new CliException(result.Message!);
        }
        EditorBuildSettingsPaths.Update(database, context.Warn);
        var path = result.NewPath!;
        return AssetJson(path, database.TryGetGuid(path, out var guid) ? guid : null);
    }

    internal static JsonObject AssetJson(string path, AssetGuid? guid)
    {
        return new JsonObject { ["path"] = path, ["guid"] = guid?.ToString() };
    }
}
