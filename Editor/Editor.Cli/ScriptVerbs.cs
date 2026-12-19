using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Scripts;

namespace SDEngine.Editor.Cli;

/// <summary>スクリプトのビルド（<c>script build</c>）。エディタには命令を送らず、この CLI の中でビルドする。</summary>
public static class ScriptVerbs
{
    /// <summary>
    /// ビルドに使う <see cref="ScriptBuilder"/> を作るところ。テストが偽のエンジンに差し替える。
    /// 既定はエディタと同じ組み立て（開発のツリーのエンジンのヘッダと SDEngine.lib、同じフォルダの Runtime.exe）。
    /// </summary>
    public static Func<ScriptBuilder> BuilderFactory { get; set; } = CreateDefaultBuilder;

    /// <summary>
    /// <c>script build</c>: <c>Assets/</c> の下の C++ をビルドし、<c>{"ok","dlls","errors":[{"file","line","message"}]}</c> を返す。
    /// ビルドの誤りは結果の JSON で返す（終了コードは 0）。
    /// </summary>
    public static JsonNode Build(CliContext context, CliArguments arguments)
    {
        // ScriptBuilder は Assets/ が無いと空の成功を返すので、プロジェクトの指定の誤りをここで失敗にする。
        var assets = Path.Combine(context.ProjectRoot, "Assets");
        if (!Directory.Exists(assets))
        {
            throw new CliException($"Assets フォルダが無い: {assets}");
        }
        var result = BuilderFactory().Build(context.ProjectRoot);
        var dlls = new JsonArray();
        if (result.Succeeded)
        {
            string[] outputs =
                [ScriptBuilder.OutputDirectory(context.ProjectRoot), ScriptBuilder.TestOutputDirectory(context.ProjectRoot)];
            foreach (var output in outputs.Where(Directory.Exists))
            {
                foreach (var dll in Directory.GetFiles(output, "*.dll").Order(StringComparer.OrdinalIgnoreCase))
                {
                    dlls.Add(dll);
                }
            }
        }
        var errors = new JsonArray();
        foreach (var error in result.Errors)
        {
            errors.Add(new JsonObject { ["file"] = error.File, ["line"] = error.Line, ["message"] = error.Message });
        }
        return new JsonObject { ["ok"] = result.Succeeded, ["dlls"] = dlls, ["errors"] = errors };
    }

    // 配るエディタの一式でのエンジンのヘッダとライブラリの置き場所は、一式に入れるときに決める。今は開発のツリーから探す。
    private static ScriptBuilder CreateDefaultBuilder()
    {
        var repositoryRoot = FindRepositoryRoot()
            ?? throw new CliException($"エンジンのソースのツリー（SDEngine.slnx）が見つからない: {AppContext.BaseDirectory} から上");
#if DEBUG
        const ScriptBuildConfiguration configuration = ScriptBuildConfiguration.Debug;
#else
        const ScriptBuildConfiguration configuration = ScriptBuildConfiguration.Release;
#endif
        var environment = ScriptBuildEnvironment.FromRepository(repositoryRoot, configuration);
        return new ScriptBuilder(new VswhereBuildToolsLocator(), environment,
            new ScriptSchemaGenerator(Path.Combine(RenderVerbs.RuntimeDirectory, "Runtime.exe")));
    }

    private static string? FindRepositoryRoot()
    {
        for (var directory = new DirectoryInfo(AppContext.BaseDirectory); directory is not null; directory = directory.Parent)
        {
            if (File.Exists(Path.Combine(directory.FullName, "SDEngine.slnx")))
            {
                return directory.FullName;
            }
        }
        return null;
    }
}
