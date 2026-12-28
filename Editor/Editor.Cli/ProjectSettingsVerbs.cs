using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;

namespace SDEngine.Editor.Cli;

/// <summary>
/// 会社名、製品名、版の操作（<c>projectsettings</c> のグループ）。読み書きはエディタと同じ <see cref="ProjectSettingsDocument"/> と
/// <see cref="ProjectSettingsCommands"/> で行う。項目の名前はアセットの YAML の名前。
/// <c>&lt;アセット&gt;</c> を省くと <c>Assets/Settings/ProjectSettings.asset</c>。
/// </summary>
public static class ProjectSettingsVerbs
{
    internal const string DefaultAsset = RenderPipelineAssetLocator.SettingsFolder + "/" + ProjectSettingsSerializer.FileName;

    /// <summary>
    /// <c>projectsettings create &lt;フォルダ&gt;</c>: Project の新規作成と同じく、アセットと <c>.meta</c> を作る。
    /// Runtime は決まった場所の 1 つだけを読むので、置き場所は新規作成と同じく固定（あれば上書きしない）。
    /// </summary>
    public static JsonNode Create(CliContext context, CliArguments arguments)
    {
        var database = AssetVerbs.RequireDatabase(context);
        var folder = AssetVerbs.Relative(context, arguments.Positionals[0]).TrimEnd('/');
        var created = new AssetFactory(database, context.Schema).Create(AssetKind.ProjectSettings, folder);
        if (!created.Path.StartsWith(folder + "/", StringComparison.Ordinal))
        {
            context.Warn($"プロジェクトの設定は決まった場所に作る: {created.Path}");
        }
        return AssetVerbs.AssetJson(created.Path, created.Guid);
    }

    /// <summary><c>projectsettings list [&lt;アセット&gt;]</c>: 3 つの値を返す。</summary>
    public static JsonNode List(CliContext context, CliArguments arguments)
    {
        var path = AssetPath(context, arguments, 0);
        return SettingsJson(context, Load(path, path));
    }

    /// <summary>
    /// <c>projectsettings set [&lt;アセット&gt;] &lt;項目&gt; &lt;値&gt;</c>: Inspector で値を変えたときと同じく、1 つの項目を書く。
    /// 空の値では、その項目の既定の値を書く。書いたあとの値を <c>list</c> と同じ形で返す。
    /// </summary>
    public static JsonNode Set(CliContext context, CliArguments arguments)
    {
        var rest = arguments.Positionals.Skip(arguments.Positionals.Count > 2 ? 1 : 0).ToArray();
        var (name, value) = (rest[0], rest[1]);
        var defaults = ProjectSettings.Default;
        Func<ProjectSettings, ProjectSettings> change = name switch
        {
            "companyName" => settings => settings with { CompanyName = value.Length > 0 ? value : defaults.CompanyName },
            "productName" => settings => settings with
            {
                ProductName = value.Length > 0 ? value : ProjectSettings.DefaultProductName(context.ProjectRoot),
            },
            "bundleVersion" => settings => settings with { Version = value.Length > 0 ? value : defaults.Version },
            _ => throw new CliException($"無い項目: {name}"),
        };
        var source = AssetPath(context, arguments, 2);
        var document = Load(source, context.OutputPath(source));
        ProjectSettingsCommands.Set(document, "Change " + name, change).Do();
        document.Save();
        return SettingsJson(context, document);
    }

    // 位置の引数が、アセットのあとの引数の数より多ければ、先頭がアセット。
    private static string AssetPath(CliContext context, CliArguments arguments, int restCount)
    {
        return context.Resolve(arguments.Positionals.Count > restCount ? arguments.Positionals[0] : DefaultAsset);
    }

    // target は、保存する先。--out があると、読むファイルと違う。
    private static ProjectSettingsDocument Load(string source, string target)
    {
        return File.Exists(source)
            ? ProjectSettingsSerializer.Read(File.ReadAllText(source), target)
            : throw new CliException($"ファイルが無い: {source}");
    }

    private static JsonObject SettingsJson(CliContext context, ProjectSettingsDocument document)
    {
        var settings = document.Settings;
        return new JsonObject
        {
            ["companyName"] = settings.CompanyName,
            ["productName"] = settings.ResolveProductName(context.ProjectRoot),
            ["bundleVersion"] = settings.Version,
        };
    }
}
