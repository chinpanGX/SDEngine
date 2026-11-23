namespace SDEngine.Editor.UiTests;

/// <summary>
/// ビルドの出力の場所。テストの dll は <c>Build/uitests/&lt;構成&gt;/</c> にあり、Editor.exe と Runtime.exe は同じ構成の
/// <c>Build/bin/&lt;構成&gt;/</c> に出る（D-ENV、Q-EDT-08）。
/// </summary>
internal static class BuildOutput
{
    /// <summary>リポジトリの直下（<c>SDEngine.slnx</c> があるフォルダ）。</summary>
    public static string RepositoryRoot { get; } = FindRepositoryRoot();

    /// <summary><c>Build/bin/&lt;構成&gt;/</c> の中のファイル。</summary>
    public static string BinFile(string name)
    {
        var configuration = new DirectoryInfo(AppContext.BaseDirectory.TrimEnd(Path.DirectorySeparatorChar)).Name;
        return Path.Combine(RepositoryRoot, "Build", "bin", configuration, name);
    }

    private static string FindRepositoryRoot()
    {
        for (var directory = new DirectoryInfo(AppContext.BaseDirectory); directory != null; directory = directory.Parent)
        {
            if (File.Exists(Path.Combine(directory.FullName, "SDEngine.slnx")))
            {
                return directory.FullName;
            }
        }
        throw new InvalidOperationException("リポジトリの直下（SDEngine.slnx）が見つからない");
    }
}

/// <summary>統合テストが起動する <c>Runtime.exe</c>（RunTests.bat が先にビルドする）。</summary>
internal static class RuntimeExe
{
    public static string Path
    {
        get
        {
            var path = BuildOutput.BinFile("Runtime.exe");
            return File.Exists(path) ? path : throw new FileNotFoundException($"Runtime.exe がまだビルドされていない: {path}", path);
        }
    }
}

/// <summary>
/// 測った値の記録（最後の人の確認のため。[実装で確定すること](docs/仕様書/実装で確定すること.md)）。
/// 標準出力と、<c>Build/TestResults/measurements.txt</c> に書く（RunTests.bat が <c>Build/test-log.txt</c> に写す）。
/// </summary>
internal static class TestLog
{
    private static readonly Lock s_gate = new();

    public static void Record(string name, TimeSpan elapsed)
    {
        Write(string.Create(System.Globalization.CultureInfo.InvariantCulture, $"[MEASURE] {name}: {elapsed.TotalSeconds:F3} s"));
    }

    /// <summary>測った値の 1 行を、そのまま記録する（時間以外の値。例: NFR-10 の遅れのフレーム数）。</summary>
    public static void Write(string line)
    {
        Console.WriteLine(line);
        try
        {
            var directory = System.IO.Path.Combine(BuildOutput.RepositoryRoot, "Build", "TestResults");
            Directory.CreateDirectory(directory);
            lock (s_gate)
            {
                File.AppendAllText(System.IO.Path.Combine(directory, "measurements.txt"), line + Environment.NewLine);
            }
        }
        catch (IOException)
        {
            // 記録の失敗で、テストを落とさない（標準出力には出した）。
        }
    }
}
