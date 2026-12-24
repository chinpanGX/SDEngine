using SDEngine.Editor.Core.Settings;

namespace SDEngine.Editor.Core.Hub;

/// <summary>Hub.exe の起動の引数。</summary>
/// <param name="ProjectsFile">プロジェクトの一覧のファイル。</param>
/// <param name="EditorArguments">Editor.exe にいつも渡す引数。</param>
/// <param name="NoActivate">窓を前面に出さず、フォーカスも取らない（テスト用）。</param>
public sealed record HubOptions(string ProjectsFile, IReadOnlyList<string> EditorArguments, bool NoActivate)
{
    private const string ProjectsFileName = "Projects.json";

    /// <summary>引数から作る。実行ファイル自身の名前は含めない。ほかの引数は無視する。</summary>
    /// <exception cref="ArgumentException">`--settings-dir` の次にフォルダが無い。</exception>
    public static HubOptions FromArgs(IReadOnlyList<string> args)
    {
        var editorArguments = new List<string>();
        var folder = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "SDEngine", "Hub");
        if (EditorSettingsPaths.DirectoryFromArgs(args) is { } directory)
        {
            // Editor.exe は作業フォルダが違うので、相対パスのままでは別のフォルダを指す。
            folder = Path.GetFullPath(directory);
            editorArguments.AddRange([EditorSettingsPaths.SettingsDirArgument, folder]);
        }
        var noActivate = EditorLaunchOptions.HasNoActivate(args);
        if (noActivate)
        {
            editorArguments.Add(EditorLaunchOptions.NoActivateArgument);
        }
        return new HubOptions(Path.Combine(folder, ProjectsFileName), editorArguments, noActivate);
    }
}
