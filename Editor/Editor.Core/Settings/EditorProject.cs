using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Scripts;

namespace SDEngine.Editor.Core.Settings;

/// <summary>
/// エディタが開くプロジェクト。Editor.exe の引数 <c>--project &lt;フォルダ&gt;</c> と <c>--scene &lt;シーン&gt;</c>、
/// 実行ファイルの場所（配る一式か、開発のツリーか）から決める。
/// </summary>
public sealed class EditorProject
{
    public const string ProjectArgument = "--project";
    public const string SceneArgument = "--scene";

    /// <summary>開発のツリーで <c>--project</c> が無いときに開くプロジェクト。エンジンのソースの根からの相対パス。</summary>
    public const string DemoProjectFolder = "Samples/Demo";

    // ランタイムの引数の名前。
    private const string RuntimeProjectDirectoryArgument = "--project-dir";

    private EditorProject()
    {
    }

    /// <summary>プロジェクトの根（<c>Assets/</c> のあるフォルダ）の絶対パス。開くプロジェクトが無ければ null。</summary>
    public string? Root { get; private init; }

    /// <summary>起動のときに開くシーンの絶対パス。指定が無いか、Hub を起動するときは null。</summary>
    public string? ScenePath { get; private init; }

    /// <summary>エンジンのソースの根（<c>SDEngine.slnx</c> のあるフォルダ）。開発のツリーで動くときだけ入る。</summary>
    public string? EngineSourceRoot { get; private init; }

    /// <summary>プロジェクトを開かずに、Hub を起動して終わるか。</summary>
    public bool StartsHub { get; private init; }

    /// <summary><c>--project</c> があったか。</summary>
    public bool HasProjectArgument { get; private init; }

    /// <summary>Editor.exe の引数から作る。実行ファイル自身の名前は含めない。ほかの引数は無視する。</summary>
    /// <param name="baseDirectory">実行ファイルのフォルダ。</param>
    /// <exception cref="ArgumentException">値が足りない、プロジェクトに <c>Assets/</c> が無い、シーンがプロジェクトの外にある。</exception>
    public static EditorProject FromArgs(IReadOnlyList<string> args, string baseDirectory)
    {
        string? project = null;
        string? scene = null;
        for (var i = 0; i < args.Count; i++)
        {
            switch (args[i])
            {
                case ProjectArgument:
                    var projectValue = Value(args, ref i, "フォルダ");
                    project ??= projectValue;
                    break;
                case SceneArgument:
                    var sceneValue = Value(args, ref i, "シーンのファイル");
                    scene ??= sceneValue;
                    break;
                case RuntimeStartupOptions.RuntimeArgArgument:
                    // 次の値はランタイムに渡す引数。ランタイムにも --scene があるので、エディタの引数として読まない。
                    i++;
                    break;
            }
        }

        // 一式を先に調べる。一式の既定の置き場はリポジトリの中なので、SDEngine.slnx を先に探すと開発のツリーに見える。
        var isPackage = ScriptBuildEnvironment.IsPackage(baseDirectory);
        var engineSourceRoot = isPackage ? null : FindEngineSourceRoot(baseDirectory);
        if (project is null && isPackage)
        {
            return new EditorProject { StartsHub = true };
        }
        // 開発のツリーの既定はデモ。デモが無いときにエンジンの根へ戻すと、Assets/ の無いフォルダを黙って開く。
        var root = project is not null ? ProjectRoot(project)
            : engineSourceRoot is null ? null
            : ProjectRoot(Path.Combine(engineSourceRoot, DemoProjectFolder));
        return new EditorProject
        {
            Root = root,
            ScenePath = scene is null ? null : SceneInProject(scene, root),
            EngineSourceRoot = engineSourceRoot,
            HasProjectArgument = project is not null,
        };
    }

    /// <summary>
    /// <c>--project</c> があれば、ランタイムの引数の先頭にプロジェクトのフォルダを足す。
    /// ランタイムは同じ引数の後ろの値を使うので、先頭に足すと、<c>--runtime-arg</c> で渡した値が勝つ。
    /// </summary>
    public RuntimeStartupOptions AddProjectDirectory(RuntimeStartupOptions startup)
    {
        return HasProjectArgument
            ? startup with { RuntimeArguments = [RuntimeProjectDirectoryArgument, Root!, .. startup.RuntimeArguments] }
            : startup;
    }

    // 引数 args[i] の次を値として返し、i を進める。
    private static string Value(IReadOnlyList<string> args, ref int i, string kind)
    {
        var name = args[i];
        i++;
        if (i >= args.Count || string.IsNullOrWhiteSpace(args[i]) || args[i].StartsWith("--", StringComparison.Ordinal))
        {
            throw new ArgumentException($"{name} の次に{kind}が必要", nameof(args));
        }
        return args[i];
    }

    private static string ProjectRoot(string project)
    {
        var root = Path.TrimEndingDirectorySeparator(Path.GetFullPath(project));
        return Directory.Exists(Path.Combine(root, "Assets"))
            ? root
            : throw new ArgumentException($"プロジェクトのフォルダに Assets/ が無い: {root}", nameof(project));
    }

    private static string SceneInProject(string scene, string? root)
    {
        if (root is null)
        {
            throw new ArgumentException($"{SceneArgument} には {ProjectArgument} が必要（開くプロジェクトが無い）: {scene}", nameof(scene));
        }
        var path = Path.GetFullPath(scene, root);
        // 先頭の文字を比べると、名前の始まりが同じ隣のフォルダを中と間違える。相対パスにして調べる。
        var relative = Path.GetRelativePath(root, path);
        var isOutside = relative == ".."
            || relative.StartsWith(".." + Path.DirectorySeparatorChar, StringComparison.Ordinal)
            || Path.IsPathRooted(relative);
        return isOutside
            ? throw new ArgumentException($"{SceneArgument} のシーンがプロジェクト {root} の外にある: {path}", nameof(scene))
            : path;
    }

    private static string? FindEngineSourceRoot(string baseDirectory)
    {
        for (var directory = new DirectoryInfo(baseDirectory); directory is not null; directory = directory.Parent)
        {
            if (File.Exists(Path.Combine(directory.FullName, "SDEngine.slnx")))
            {
                return directory.FullName;
            }
        }
        return null;
    }
}
