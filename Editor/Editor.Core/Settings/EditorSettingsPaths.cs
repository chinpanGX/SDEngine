namespace SDEngine.Editor.Core.Settings;

/// <summary>
/// エディタの設定の置き場所（D-ENG-52 (7)）。既定は `%LOCALAPPDATA%\SDEngine\Editor\`。
/// Editor.exe の引数 `--settings-dir &lt;フォルダ&gt;` で替える（D-EDT-16。UI テストが本物の設定を壊さないため）。
/// </summary>
public sealed class EditorSettingsPaths
{
    public const string SettingsDirArgument = "--settings-dir";

    private EditorSettingsPaths(string directory)
    {
        Directory = directory;
    }

    /// <summary>設定のフォルダ。</summary>
    public string Directory { get; }

    /// <summary>ドッキングのレイアウト（AvalonDock の保存形式）のファイル。</summary>
    public string LayoutFile => Path.Combine(Directory, "Layout.xml");

    /// <summary>ランタイムの起動の設定（<see cref="Connection.RuntimeLaunchSettings"/>）のファイル。</summary>
    public string RuntimeLaunchFile => Path.Combine(Directory, "RuntimeLaunch.json");

    /// <summary>Game View のツールバーの選択（Aspect、Res、Stats。FR-GV-01）のファイル。</summary>
    public string GameViewFile => Path.Combine(Directory, "GameView.json");

    /// <summary>Editor.exe の引数から作る。実行ファイル自身の名前は含めない。ほかの引数は無視する。</summary>
    /// <exception cref="ArgumentException">`--settings-dir` の次にフォルダが無い。</exception>
    public static EditorSettingsPaths FromArgs(IReadOnlyList<string> args)
    {
        string? directory = null;
        for (var i = 0; i < args.Count; i++)
        {
            if (args[i] != SettingsDirArgument)
            {
                continue;
            }
            if (i + 1 >= args.Count || string.IsNullOrWhiteSpace(args[i + 1])
                || args[i + 1].StartsWith("--", StringComparison.Ordinal))
            {
                throw new ArgumentException($"{SettingsDirArgument} の次にフォルダが必要", nameof(args));
            }
            directory ??= args[i + 1];
            i++;
        }

        if (directory is not null)
        {
            return new EditorSettingsPaths(directory);
        }
        var localAppData = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
        return new EditorSettingsPaths(Path.Combine(localAppData, "SDEngine", "Editor"));
    }
}
