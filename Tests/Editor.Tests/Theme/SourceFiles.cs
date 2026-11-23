namespace SDEngine.Editor.Tests.Theme;

internal static class SourceFiles
{
    /// <summary>root の下のファイルを返す。ビルドの出力（bin、obj）は含めない。</summary>
    public static IEnumerable<string> Under(string root, params string[] patterns)
    {
        return patterns
            .SelectMany(pattern => Directory.EnumerateFiles(root, pattern, SearchOption.AllDirectories))
            .Where(path => !path.Split(Path.DirectorySeparatorChar).Any(part => part is "bin" or "obj"))
            .OrderBy(path => path, StringComparer.Ordinal);
    }
}
