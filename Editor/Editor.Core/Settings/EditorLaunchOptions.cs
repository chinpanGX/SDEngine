namespace SDEngine.Editor.Core.Settings;

/// <summary>
/// Editor.exe の起動の引数のうち、テスト用の指定（D-PH-31）。
/// `--no-activate` が付くと、メインウィンドウを前面に出さず、フォーカスも取らない（UI テストが利用者の入力を奪わないため）。
/// </summary>
public static class EditorLaunchOptions
{
    public const string NoActivateArgument = "--no-activate";

    /// <summary>引数に <see cref="NoActivateArgument"/> があるか。</summary>
    public static bool HasNoActivate(IEnumerable<string> args)
    {
        return args.Contains(NoActivateArgument, StringComparer.Ordinal);
    }
}
