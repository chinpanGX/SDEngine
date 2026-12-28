using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Scripts;

namespace SDEngine.Editor.Cli;

/// <summary>ゲームの一式を作る（<c>build player</c>）。エディタには命令を送らず、この CLI の中で作る。</summary>
public static class BuildVerbs
{
    private const string AssetsPrefix = "Assets/";

    // エンジンのビジュアルテストのシーンと資材。エディタで開けるように Assets/ に置くが、ゲームの中身ではないので一式に入れない。
    private const string VisualTestsPrefix = "Assets/VisualTests/";

    // 出力のフォルダにはエディタのファイルも入っている。除くものではなく写すものを並べ、新しく増えたファイルが一式に紛れないようにする。
    // ThirdPartyNotices.txt は、Runtime.exe に入っている外部のライブラリのライセンス文。無いまま配ると、ライセンスに反する。
    private static readonly string[] s_requiredFiles = ["Runtime.exe", "SDEngine.dll", "ThirdPartyNotices.txt"];
    private static readonly string[] s_optionalFiles = ["dxcompiler.dll", "dxil.dll", "WinPixEventRuntime.dll"];
    private const string ShadersFolder = "Shaders/";
    private static readonly (string Folder, string Pattern)[] s_optionalFolders =
        [("D3D12/", "*.dll"), ("Resources/", "*"), ("Fonts/", "*")];

    /// <summary>
    /// <c>build player [&lt;scene&gt;] --out &lt;folder&gt;</c>: スクリプトをビルドし、<c>Runtime.exe</c> を引数なしで起動できる一式を
    /// <c>--out</c> に作る。<c>{"ok","build","out","files"}</c> を返す。<c>files</c> は写したファイルの数で、<c>player.json</c> を含まない。
    /// シーンを省くと、書き出すシーンの一覧の 0 番から始まる。
    /// ビルドの誤りでは <c>--out</c> を作らず、<c>{"ok":false,"build"}</c> を返す（終了コードは 0）。
    /// </summary>
    public static JsonNode Player(CliContext context, CliArguments arguments)
    {
        var target = Path.TrimEndingDirectorySeparator(context.Resolve(
            arguments.Get("out") ?? throw new CliUsageException("build player には --out <フォルダ> が要る")));
        var config = SelectScenes(context, arguments.Positionals.Count > 0 ? arguments.Positionals[0] : null);
        AddProjectSettings(context, config);
        // Assets/ の中に作ると、次のビルドで一式がアセットとして読まれ、.meta の GUID とスクリプトが重なる。
        if (IsInAssets(context.Display(target) + "/"))
        {
            throw new CliException($"--out が Assets/ の中にある: {target}");
        }
        RequireRuntimeFiles();

        var build = ScriptVerbs.Build(context, arguments);
        if (!(bool)build["ok"]!)
        {
            return new JsonObject { ["ok"] = false, ["build"] = build };
        }
        var targetExisted = Directory.Exists(target);
        if (File.Exists(target) || (targetExisted && Directory.EnumerateFileSystemEntries(target).Any()))
        {
            throw new CliException($"--out が空のフォルダでない: {target}");
        }

        // 写し始める前に一覧を作り終える。写した先が写す元の下にあっても、写したものをまた写さない。
        var files = ListFiles(context);
        try
        {
            foreach (var (source, relative) in files)
            {
                var destination = Path.Combine(target, relative);
                Directory.CreateDirectory(Path.GetDirectoryName(destination)!);
                File.Copy(source, destination);
                // File.Copy は読み取り専用の属性も写す。残すと、途中で失敗したときに消せない。
                File.SetAttributes(destination, FileAttributes.Normal);
            }
            using var player = File.CreateText(Path.Combine(target, "player.json"));
            CliContext.WriteJson(player, config);
        }
        catch
        {
            RemovePartial(context, target, targetExisted);
            throw;
        }
        return new JsonObject { ["ok"] = true, ["build"] = build, ["out"] = target, ["files"] = files.Count };
    }

    /// <summary>最初のシーンと、書き出すシーンの一覧のオンの行を調べ、<c>player.json</c> の中身を返す。</summary>
    private static JsonObject SelectScenes(CliContext context, string? argument)
    {
        var scene = argument is null ? null : CheckScene(context, context.Resolve(argument), context.Resolve(argument));
        // context.Database は足りない .meta を作るので使わない。一覧のパスは、ファイルに書かれたまま読む。
        var list = context.Resolve(EditorBuildSettingsSerializer.AssetPath);
        if (!File.Exists(list))
        {
            return new JsonObject
            {
                ["startScene"] = scene ?? throw new CliException($"シーンの引数を省くには、書き出すシーンの一覧が要る: {list}"),
            };
        }
        var scenes = EditorBuildSettingsSerializer.ReadFile(list).Scenes
            .Where(row => row.Enabled)
            .Select(row => CheckScene(context, context.Resolve(row.Path), $"{row.Path}（{EditorBuildSettingsSerializer.FileName} の行）"))
            .ToList();
        if (scenes.Count == 0)
        {
            throw new CliException($"書き出すシーンの一覧に、オンのシーンが無い: {list}");
        }
        var start = scene is null ? scenes[0] : scenes.Find(row => row.Equals(scene, StringComparison.OrdinalIgnoreCase));
        return new JsonObject
        {
            ["startScene"] = start ?? throw new CliException($"シーンが、書き出すシーンの一覧のオンの行に無い: {scene}"),
            ["scenes"] = new JsonArray([.. scenes.Select(row => (JsonNode)row)]),
        };
    }

    /// <summary>会社名、製品名、版を <c>player.json</c> の中身に足す。アセットが無ければ既定の値。</summary>
    private static void AddProjectSettings(CliContext context, JsonObject config)
    {
        // 読めないアセットは、既定の値で続けずに失敗にする。違う製品名のゲームを、気づかずに配らないため。
        var path = context.Resolve(ProjectSettingsVerbs.DefaultAsset);
        var settings = File.Exists(path) ? ProjectSettingsSerializer.ReadFile(path).Settings : ProjectSettings.Default;
        config["companyName"] = settings.CompanyName;
        config["productName"] = settings.ResolveProductName(context.ProjectRoot);
        config["version"] = settings.Version;
    }

    /// <summary>一式に入るシーンかを調べ、<c>Assets/</c> から始まるパスを返す。<paramref name="label"/> は失敗の文に出す。</summary>
    private static string CheckScene(CliContext context, string scene, string label)
    {
        if (!File.Exists(scene))
        {
            throw new CliException($"ファイルが無い: {label}");
        }
        var relative = context.Display(scene);
        if (!IsInAssets(relative))
        {
            throw new CliException($"シーンが Assets/ の外にある: {label}");
        }
        // 一式に入れないフォルダのシーンを書くと、起動か切り替えのできない一式になる。
        if (IsInVisualTests(relative))
        {
            throw new CliException($"シーンが {VisualTestsPrefix} の中にある（ゲームの一式に入れない）: {label}");
        }
        // 引数は assets/ とも書ける。一式のフォルダの名前は Assets なので、先頭をそろえる。
        return AssetsPrefix + relative[AssetsPrefix.Length..];
    }

    private static bool IsInAssets(string relative) => relative.StartsWith(AssetsPrefix, StringComparison.OrdinalIgnoreCase);

    // 区切りまで比べる。名前の先頭が同じだけのフォルダ（Assets/VisualTestsExtra/）は、ゲームのアセット。
    private static bool IsInVisualTests(string relative) =>
        relative.Replace('\\', '/').StartsWith(VisualTestsPrefix, StringComparison.OrdinalIgnoreCase);

    private static string RuntimePath(string name) => Path.GetFullPath(Path.Combine(RenderVerbs.RuntimeDirectory, name));

    private static void RequireRuntimeFiles()
    {
        foreach (var name in s_requiredFiles.Append(ShadersFolder))
        {
            // Path.Exists は、末尾に / のある名前ではフォルダだけを見つける。
            if (!Path.Exists(RuntimePath(name)))
            {
                throw new CliException($"{name} が無い: {RuntimePath(name)}");
            }
        }
    }

    /// <summary>写すファイルの（元の絶対パス、一式での相対パス）の一覧。無くてもよいものが無ければ警告する。</summary>
    private static List<(string Source, string Relative)> ListFiles(CliContext context)
    {
        var files = new List<(string Source, string Relative)>();
        files.AddRange(s_requiredFiles.Select(name => (RuntimePath(name), name)));
        AddFolder(files, RuntimePath(ShadersFolder), ShadersFolder, "*");
        foreach (var name in s_optionalFiles)
        {
            if (File.Exists(RuntimePath(name)))
            {
                files.Add((RuntimePath(name), name));
            }
            else
            {
                WarnMissing(context, name);
            }
        }
        foreach (var (folder, pattern) in s_optionalFolders)
        {
            if (!AddFolder(files, RuntimePath(folder), folder, pattern))
            {
                WarnMissing(context, folder);
            }
        }
        // ビルドの結果の dlls にはテスト用の DLL も入るので、ゲームの DLL のフォルダから選ぶ。下の obj/ は写さない。
        AddFolder(files, ScriptBuilder.OutputDirectory(context.ProjectRoot), "Library/ScriptAssemblies/", "*.dll", SearchOption.TopDirectoryOnly);
        AddFolder(files, Path.Combine(context.ProjectRoot, "Assets"), AssetsPrefix, "*");
        files.RemoveAll(file => IsInVisualTests(file.Relative));
        return files;
    }

    private static void WarnMissing(CliContext context, string name) => context.Warn($"{name} が無いので写さない: {RuntimePath(name)}");

    /// <summary>フォルダのファイルを一覧に足す。1 つも無ければ false。</summary>
    private static bool AddFolder(List<(string Source, string Relative)> files, string source, string relative, string pattern,
        SearchOption search = SearchOption.AllDirectories)
    {
        if (!Directory.Exists(source))
        {
            return false;
        }
        var found = Directory.GetFiles(source, pattern, search);
        files.AddRange(found.Select(file => (file, relative + Path.GetRelativePath(source, file))));
        return found.Length > 0;
    }

    /// <summary>途中まで作った一式を消す。初めからあった空のフォルダは残す。</summary>
    private static void RemovePartial(CliContext context, string target, bool targetExisted)
    {
        try
        {
            if (!Directory.Exists(target))
            {
                return;
            }
            if (!targetExisted)
            {
                Directory.Delete(target, true);
                return;
            }
            foreach (var folder in Directory.GetDirectories(target))
            {
                Directory.Delete(folder, true);
            }
            foreach (var file in Directory.GetFiles(target))
            {
                File.Delete(file);
            }
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            // 片付けの失敗で、元の失敗の理由を隠さない。
            context.Warn($"途中まで作った一式を消せない: {target}: {e.Message}");
        }
    }
}
