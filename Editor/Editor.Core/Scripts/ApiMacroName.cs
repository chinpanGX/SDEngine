namespace SDEngine.Editor.Core.Scripts;

/// <summary>DLL ごとの export と import を切り替えるマクロの名前を作る。</summary>
public static class ApiMacroName
{
    /// <summary>DLL の名前を大文字にし、英数字でない字を <c>_</c> にして、<c>_API</c> を付ける。</summary>
    public static string For(string dllName)
    {
        ArgumentException.ThrowIfNullOrEmpty(dllName);
        var chars = dllName.Select(c => char.IsAsciiLetterOrDigit(c) ? char.ToUpperInvariant(c) : '_').ToArray();
        return new string(chars) + "_API";
    }
}
