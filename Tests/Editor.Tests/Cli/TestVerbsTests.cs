using System.Text.Json.Nodes;
using SDEngine.Editor.Cli;
using SDEngine.Editor.Core.Scripts;
using SDEngine.Editor.Tests.Scripts;
using Xunit;

namespace SDEngine.Editor.Tests.Cli;

/// <summary>
/// <c>test edit</c> と <c>test play</c>: スクリプトをビルドしてから Runtime.exe にテストを実行させ、結果を JSON で返す。
/// Runtime.exe は起こさず、起こすところを差し替える。
/// </summary>
[Collection(RenderLauncherCollection.Name)]
public sealed class TestVerbsTests : IDisposable
{
    private const string HealthSource = """
        #include "SDEngineStub.h"

        struct Health
        {
            float value = 100.0f;
        };

        ASSEMBLY_CPP_API float HealthDefault()
        {
            return Health{}.value + static_cast<float>(SdEngineStubVersion());
        }
        """;

    private const string PassedJson =
        """{"mode":"play","tests":[{"assembly":"GameTests","name":"Foo","passed":true,"failures":[],"frames":10}]}""";

    private const string FailedJson =
        """{"mode":"edit","tests":[{"assembly":"GameTests","name":"A","passed":true,"failures":[]},{"assembly":"GameTests","name":"B","passed":false,"failures":[{"file":"B.cpp","line":7,"message":"x == 1"}]}]}""";

    private readonly CliTestHost _host = new();
    private readonly ScriptTestProject _project = new();
    private readonly IRuntimeLauncher _launcher = RenderVerbs.Launcher;
    private readonly string _runtimeDirectory = RenderVerbs.RuntimeDirectory;
    private readonly Func<ScriptBuilder> _factory = ScriptVerbs.BuilderFactory;

    public TestVerbsTests()
    {
        // Runtime.exe のあるフォルダの代わり（中身は見ない。あることだけを確かめる）。
        RenderVerbs.RuntimeDirectory = _host.Root;
        File.WriteAllText(_host.PathOf("Runtime.exe"), "");
    }

    public void Dispose()
    {
        RenderVerbs.Launcher = _launcher;
        RenderVerbs.RuntimeDirectory = _runtimeDirectory;
        ScriptVerbs.BuilderFactory = _factory;
        _project.Dispose();
        _host.Dispose();
    }

    private static FakeLauncher UseFake(string? results, RuntimeRunResult result)
    {
        var fake = new FakeLauncher(results, result);
        RenderVerbs.Launcher = fake;
        return fake;
    }

    // コンパイルするテストは、スクリプトを置ける一時プロジェクトを使う。エンジンは偽のもので、schema を書く Runtime.exe は起こさない。
    private CliResult RunWithScripts(params string[] args)
    {
        var environment = _project.CreateEngineStub();
        ScriptVerbs.BuilderFactory = () => new ScriptBuilder(ScriptTestProject.Locator, environment,
            new ScriptSchemaGenerator("Runtime.exe", (_, _) => new ToolResult(0, "")));
        RenderVerbs.RuntimeDirectory = _project.Root;
        File.WriteAllText(Path.Combine(_project.Root, "Runtime.exe"), "");
        using var output = new StringWriter();
        using var error = new StringWriter();
        var code = CliApp.Run([.. args, "--project", _project.Root], output, error);
        return new CliResult(code, output.ToString(), error.ToString());
    }

    private static JsonArray TestsOf(string results) => JsonNode.Parse(results)!["tests"]!.AsArray();

    [Fact]
    public void PlayPassesFilterAndReturnsTests()
    {
        var fake = UseFake(PassedJson, new RuntimeRunResult(0, ""));

        var result = _host.Run("test", "play", "--filter", "Foo");

        Assert.True(result.ExitCode == 0, result.Error);
        Assert.Equal(Path.GetFullPath(_host.PathOf("Runtime.exe")), fake.Executable);
        Assert.Equal(
            ["--run-tests", "play", "--project-dir", _host.Root, "--test-results", fake.ResultsPath!, "--test-filter", "Foo"],
            fake.Arguments!);
        Assert.Equal(_host.Root, fake.WorkingDirectory);
        Assert.Equal(TimeSpan.FromMinutes(10), fake.Timeout);
        Assert.False(fake.ResultsExistedAtStart);
        Assert.False(File.Exists(fake.ResultsPath));
        var json = JsonNode.Parse(result.Output)!;
        Assert.True(json["ok"]!.GetValue<bool>());
        Assert.True(json["build"]!["ok"]!.GetValue<bool>());
        Assert.True(JsonNode.DeepEquals(TestsOf(PassedJson), json["tests"]), result.Output);
    }

    [Fact]
    public void EditWithoutFilterOmitsTestFilter()
    {
        var fake = UseFake("""{"mode":"edit","tests":[]}""", new RuntimeRunResult(0, ""));

        var result = _host.Run("test", "edit");

        Assert.True(result.ExitCode == 0, result.Error);
        Assert.Equal(
            ["--run-tests", "edit", "--project-dir", _host.Root, "--test-results", fake.ResultsPath!],
            fake.Arguments!);
        var json = JsonNode.Parse(result.Output)!;
        Assert.Empty(json["tests"]!.AsArray());
        Assert.True(json["ok"]!.GetValue<bool>());
    }

    [Fact]
    public void BuildsScriptsBeforeRunning()
    {
        var fake = UseFake(PassedJson, new RuntimeRunResult(0, ""));
        _project.Write("Health.cpp", HealthSource);

        var result = RunWithScripts("test", "edit");

        Assert.True(result.ExitCode == 0, result.Error);
        Assert.Equal(1, fake.Calls);
        var build = JsonNode.Parse(result.Output)!["build"]!;
        Assert.True(build["ok"]!.GetValue<bool>(), result.Output);
        Assert.Contains(build["dlls"]!.AsArray(), d =>
            string.Equals(Path.GetFileName(d!.GetValue<string>()), "Assembly-Cpp.dll", StringComparison.OrdinalIgnoreCase));
    }

    [Theory]
    [InlineData(1)]
    [InlineData(0)]
    public void FailedTestReturnsZeroAndOkFalse(int runtimeExitCode)
    {
        UseFake(FailedJson, new RuntimeRunResult(runtimeExitCode, ""));

        var result = _host.Run("test", "edit");

        Assert.Equal(0, result.ExitCode);
        Assert.Equal("", result.Error);
        var json = JsonNode.Parse(result.Output)!;
        Assert.False(json["ok"]!.GetValue<bool>());
        Assert.Equal(2, json["tests"]!.AsArray().Count);
        Assert.True(JsonNode.DeepEquals(TestsOf(FailedJson), json["tests"]), result.Output);
    }

    [Fact]
    public void BuildErrorSkipsRuntime()
    {
        var fake = UseFake(PassedJson, new RuntimeRunResult(0, ""));
        _project.Write("Health.cpp", HealthSource);
        var bad = _project.Write("Bad.cpp", """
            int Bad()
            {
                int value = "text";
                return value;
            }
            """);

        var result = RunWithScripts("test", "play");

        Assert.Equal(0, fake.Calls);
        Assert.True(result.ExitCode == 0, result.Error);
        var json = JsonNode.Parse(result.Output)!;
        Assert.False(json["ok"]!.GetValue<bool>());
        Assert.Empty(json["tests"]!.AsArray());
        Assert.Contains(json["build"]!["errors"]!.AsArray(), e =>
            string.Equals(e!["file"]!.GetValue<string>(), bad, StringComparison.OrdinalIgnoreCase)
            && e["line"]!.GetValue<int>() == 3);
    }

    [Fact]
    public void NoResultsReturnsOneWithExitCode()
    {
        UseFake(null, new RuntimeRunResult(3, "最後の行", "[ERROR] 原因"));

        var result = _host.Run("test", "edit");

        Assert.Equal(1, result.ExitCode);
        Assert.Equal("", result.Output);
        // 「3」だけを探すと一時フォルダのパスの数字で通るので、見出しごと探す。
        Assert.Contains("終了コード 3", result.Error);
        Assert.Contains("標準出力の最後の行: 最後の行", result.Error);
        Assert.Contains("標準エラーの最後の行: [ERROR] 原因", result.Error);
    }

    [Fact]
    public void TimeoutReturnsOne()
    {
        var fake = UseFake(PassedJson, new RuntimeRunResult(null, "途中"));

        var result = _host.Run("test", "edit");

        Assert.Equal(1, result.ExitCode);
        Assert.Contains("10 分", result.Error);
        Assert.Contains("途中", result.Error);
        Assert.False(File.Exists(fake.ResultsPath));
    }

    [Theory]
    [InlineData("")]
    [InlineData("""{"mode":"edit","tests":[""")]
    [InlineData("[]")]
    [InlineData("{}")]
    [InlineData("""{"tests":[{"passed":"true"}]}""")]
    public void UnreadableResultsReturnsOneWithExitCode(string results)
    {
        UseFake(results, new RuntimeRunResult(1, ""));

        var result = _host.Run("test", "edit");

        Assert.Equal(1, result.ExitCode);
        Assert.Contains("終了コード 1", result.Error);
    }

    [Fact]
    public void LauncherReturnsLastLineOfEachStream()
    {
        var result = _launcher.Run(
            Path.Combine(Environment.SystemDirectory, "cmd.exe"),
            ["/d", "/c", "echo out1& echo out2& echo err1 1>&2& echo err2 1>&2& exit 2"],
            _host.Root,
            TimeSpan.FromMinutes(1));

        Assert.Equal(new RuntimeRunResult(2, "out2", "err2"), result);
    }

    [Fact]
    public void MissingRuntimeExeReturnsOne()
    {
        File.Delete(_host.PathOf("Runtime.exe"));
        var fake = UseFake(PassedJson, new RuntimeRunResult(0, ""));
        var builds = 0;
        ScriptVerbs.BuilderFactory = () =>
        {
            ++builds;
            throw new InvalidOperationException("Runtime.exe が無いときはビルドしない");
        };

        var result = _host.Run("test", "edit");

        Assert.Equal(0, fake.Calls);
        Assert.Equal(0, builds);
        Assert.Equal(1, result.ExitCode);
        Assert.Contains("Runtime.exe が無い", result.Error);
    }

    [Fact]
    public void HelpJsonListsTestVerbs()
    {
        var result = _host.Run("help", "--json");

        Assert.Equal(0, result.ExitCode);
        var commands = JsonNode.Parse(result.Output)!["commands"]!.AsArray()
            .Where(c => (string?)c!["group"] == "test").ToList();
        Assert.Equal(["edit", "play"], commands.Select(c => (string?)c!["verb"]).Order(StringComparer.Ordinal));
        foreach (var command in commands)
        {
            Assert.Empty(command!["arguments"]!.AsArray());
            var option = Assert.Single(command["options"]!.AsArray())!;
            Assert.Equal("filter", (string?)option["name"]);
            Assert.Equal("<regex>", (string?)option["value"]);
        }
    }

    [Theory]
    [InlineData(3)]
    [InlineData(-1073741819)]
    public void AbnormalExitWithResults(int runtimeExitCode)
    {
        var fake = UseFake(PassedJson, new RuntimeRunResult(runtimeExitCode, "最後の行"));

        var result = _host.Run("test", "edit");

        Assert.Equal(1, result.ExitCode);
        Assert.Equal("", result.Output);
        Assert.Contains(FormattableString.Invariant($"終了コード {runtimeExitCode}"), result.Error);
        Assert.Contains("最後の行", result.Error);
        Assert.False(File.Exists(fake.ResultsPath));
    }

    /// <summary>Runtime.exe の代わり。渡されたものを覚え、決めた文字列を <c>--test-results</c> の先に書く（null なら書かない）。</summary>
    private sealed class FakeLauncher(string? results, RuntimeRunResult result) : IRuntimeLauncher
    {
        public int Calls { get; private set; }

        public string? Executable { get; private set; }

        public string[]? Arguments { get; private set; }

        public string? WorkingDirectory { get; private set; }

        public TimeSpan Timeout { get; private set; }

        public string? ResultsPath { get; private set; }

        public bool ResultsExistedAtStart { get; private set; }

        public RuntimeRunResult Run(string executable, IReadOnlyList<string> arguments, string workingDirectory, TimeSpan timeout)
        {
            ++Calls;
            Executable = executable;
            Arguments = [.. arguments];
            WorkingDirectory = workingDirectory;
            Timeout = timeout;
            ResultsPath = Arguments[Array.IndexOf(Arguments, "--test-results") + 1];
            ResultsExistedAtStart = File.Exists(ResultsPath);
            if (results is not null)
            {
                File.WriteAllText(ResultsPath, results);
            }
            return result;
        }
    }
}
