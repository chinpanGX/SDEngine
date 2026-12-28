namespace SDEngine.Editor.UiTests;

/// <summary>
/// ビルドの出力の場所。テストの dll は <c>Build/uitests/&lt;構成&gt;/</c> にあり、Editor.exe と Runtime.exe は同じ構成の
/// <c>Build/bin/&lt;構成&gt;/</c> に出る。x64 では <c>Build/x64/</c> の下で同じ並びになる。
/// </summary>
internal static class BuildOutput
{
    /// <summary>リポジトリの直下（<c>SDEngine.slnx</c> があるフォルダ）。</summary>
    public static string RepositoryRoot { get; } = FindRepositoryRoot();

    /// <summary>デモのプロジェクトの根（<c>Assets/</c> があるフォルダ）。<c>--project</c> の無い Editor.exe が開く。</summary>
    public static string DemoProject { get; } = Path.Combine(RepositoryRoot, "Samples", "Demo");

    /// <summary><c>Build/bin/&lt;構成&gt;/</c> の中のファイル。テストの dll と同じ対象（Arm64 か x64）と構成のものを返す。</summary>
    public static string BinFile(string name)
    {
        return Path.Combine(BuildRoot, "bin", s_testDirectory.Name, name);
    }

    /// <summary>
    /// テストの dll と同じ対象の出力のフォルダ（Arm64 は <c>Build/</c>、x64 は <c>Build/x64/</c>）。
    /// 測定値と証拠の出力はこの下に書き、別の対象の出力を上書きしない。
    /// </summary>
    public static string BuildRoot => s_testDirectory.Parent!.Parent!.FullName;

    // テストの dll のフォルダ（uitests/<構成>/）から数える。Build/ と Build/x64/ のどちらでも同じ並びになる
    private static readonly DirectoryInfo s_testDirectory = new(AppContext.BaseDirectory.TrimEnd(Path.DirectorySeparatorChar));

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

    private static readonly string s_dataDirectory = System.IO.Path.Combine(
        System.IO.Path.GetTempPath(), "SDEngine.UiTests", $"data-{Environment.ProcessId}");

    /// <summary>利用者の本物のセーブデータに触らないための引数。自動テストだと見分けられない起動（窓を出す起動）に付ける。</summary>
    public static string[] DataArguments { get; } = ["--persistent-data-dir", s_dataDirectory];

    static RuntimeExe()
    {
        AppDomain.CurrentDomain.ProcessExit += (_, _) =>
        {
            try
            {
                Directory.Delete(s_dataDirectory, recursive: true);
            }
            catch (Exception exception) when (exception is IOException or UnauthorizedAccessException)
            {
                // 保存のフォルダを使わないテストでは、初めから無い。消せない残りで、テストの結果を変えない。
            }
        };
    }
}

/// <summary>
/// 測った値の記録（最後の人の確認のため）。
/// 標準出力と、<c>Build/TestResults/measurements.txt</c>（x64 は <c>Build/x64/</c> の下）に書く（RunTests.bat が <c>Build/test-log.txt</c> に写す）。
/// </summary>
internal static class TestLog
{
    private static readonly Lock s_gate = new();

    public static void Record(string name, TimeSpan elapsed)
    {
        Write(string.Create(System.Globalization.CultureInfo.InvariantCulture, $"[MEASURE] {name}: {elapsed.TotalSeconds:F3} s"));
    }

    /// <summary>測った値の 1 行を、そのまま記録する（時間以外の値。例: 値の変更から反映までの遅れのフレーム数）。</summary>
    public static void Write(string line)
    {
        Console.WriteLine(line);
        try
        {
            var directory = System.IO.Path.Combine(BuildOutput.BuildRoot, "TestResults");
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
