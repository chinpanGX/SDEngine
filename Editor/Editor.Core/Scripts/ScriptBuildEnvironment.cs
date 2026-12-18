namespace SDEngine.Editor.Core.Scripts;

/// <summary>スクリプトのビルドの構成。エンジンの DLL と同じものにする（C ランタイムの版が合わないと動かない）。</summary>
public enum ScriptBuildConfiguration
{
    Debug,
    Release,
}

/// <summary>
/// スクリプトのビルドに渡す、エンジンの側の入力。
/// 場所は開発のツリーと配るエディタの一式で違うので、ここでは探さず、呼ぶ側が渡す。
/// </summary>
/// <param name="IncludeDirectories">エンジンのヘッダのフォルダ。</param>
/// <param name="EngineLibrary">エンジンの DLL のインポートライブラリ（<c>SDEngine.lib</c>）のフルパス。</param>
/// <param name="Configuration">エンジンと同じ構成。</param>
public sealed record ScriptBuildEnvironment(
    IReadOnlyList<string> IncludeDirectories,
    string EngineLibrary,
    ScriptBuildConfiguration Configuration)
{
    /// <summary>配るエディタの一式の中で、エンジンのヘッダを置くフォルダの名前。一式を作るスクリプトと合わせる。</summary>
    public const string PackageIncludeFolder = "include";

    /// <summary>エンジンの DLL のインポートライブラリの名前。</summary>
    public const string EngineLibraryName = "SDEngine.lib";

    /// <summary>
    /// 配るエディタの一式のフォルダから、ヘッダ（<c>include</c>）と <c>SDEngine.lib</c> を使う環境を作る。
    /// 一式は Release でビルドしたエンジンを入れるので、構成の既定は Release にする。
    /// </summary>
    public static ScriptBuildEnvironment FromPackage(
        string packageDirectory, ScriptBuildConfiguration configuration = ScriptBuildConfiguration.Release)
    {
        var root = Path.GetFullPath(packageDirectory);
        return new ScriptBuildEnvironment(
            [Path.Combine(root, PackageIncludeFolder)], Path.Combine(root, EngineLibraryName), configuration);
    }

    /// <summary>
    /// 開発のツリー（リポジトリの根）から、エンジンのヘッダと、ビルドした <c>SDEngine.lib</c> を使う環境を作る。
    /// エンジンのヘッダが読む外部のライブラリのヘッダも入れる。
    /// </summary>
    public static ScriptBuildEnvironment FromRepository(string repositoryRoot, ScriptBuildConfiguration configuration)
    {
        var root = Path.GetFullPath(repositoryRoot);
        return new ScriptBuildEnvironment(
            [
                Path.Combine(root, "Runtime"),
                Path.Combine(root, "External", "json", "single_include"),
                Path.Combine(root, "External", "entt", "src"),
            ],
            Path.Combine(root, "Build", "lib", configuration.ToString(), EngineLibraryName), configuration);
    }

    /// <summary>フォルダが、ヘッダと <c>SDEngine.lib</c> を持つ一式かどうか。</summary>
    public static bool IsPackage(string directory) =>
        Directory.Exists(Path.Combine(directory, PackageIncludeFolder))
        && File.Exists(Path.Combine(directory, EngineLibraryName));
}
