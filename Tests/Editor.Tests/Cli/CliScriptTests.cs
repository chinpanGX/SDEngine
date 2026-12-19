using System.Text.Json.Nodes;
using SDEngine.Editor.Cli;
using SDEngine.Editor.Core.Scripts;
using SDEngine.Editor.Tests.Scripts;
using Xunit;

namespace SDEngine.Editor.Tests.Cli;

/// <summary><c>script build</c>: エディタを起こさずにスクリプトをビルドし、結果を JSON で返す。</summary>
[Collection(RenderLauncherCollection.Name)]
public sealed class CliScriptTests : IDisposable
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

    private readonly ScriptTestProject _project = new();
    private readonly Func<ScriptBuilder> _factory = ScriptVerbs.BuilderFactory;

    public void Dispose()
    {
        ScriptVerbs.BuilderFactory = _factory;
        _project.Dispose();
    }

    private (int ExitCode, string Output, string Error) Run(params string[] args)
    {
        using var output = new StringWriter();
        using var error = new StringWriter();
        var code = CliApp.Run([.. args, "--project", _project.Root], output, error);
        return (code, output.ToString(), error.ToString());
    }

    // エンジンは偽のものを使い、schema を書く Runtime.exe は起こさない（schema.json が無いプロジェクトとして扱われる）。
    private void UseEngineStub()
    {
        var environment = _project.CreateEngineStub();
        ScriptVerbs.BuilderFactory = () => new ScriptBuilder(ScriptTestProject.Locator, environment,
            new ScriptSchemaGenerator("Runtime.exe", (_, _) => new ToolResult(0, "")));
    }

    [Fact]
    public void Build_succeeds_and_reports_the_built_dlls()
    {
        UseEngineStub();
        _project.Write("Health.cpp", HealthSource);

        var result = Run("script", "build");

        Assert.True(result.ExitCode == 0, result.Error);
        var json = JsonNode.Parse(result.Output)!;
        Assert.True(json["ok"]!.GetValue<bool>(), result.Output);
        Assert.Empty(json["errors"]!.AsArray());
        var dlls = json["dlls"]!.AsArray().Select(d => d!.GetValue<string>()).ToList();
        Assert.Contains(dlls, d => string.Equals(Path.GetFileName(d), "Assembly-Cpp.dll", StringComparison.OrdinalIgnoreCase));
        Assert.All(dlls, d => Assert.True(File.Exists(d), d));
    }

    [Fact]
    public void Build_with_a_type_error_reports_the_file_and_line()
    {
        UseEngineStub();
        _project.Write("Health.cpp", HealthSource);
        var bad = _project.Write("Bad.cpp", """
            int Bad()
            {
                int value = "text";
                return value;
            }
            """);

        var result = Run("script", "build");

        Assert.True(result.ExitCode == 0, result.Error);
        var json = JsonNode.Parse(result.Output)!;
        Assert.False(json["ok"]!.GetValue<bool>());
        Assert.Empty(json["dlls"]!.AsArray());
        Assert.Contains(json["errors"]!.AsArray(), e =>
            string.Equals(e!["file"]!.GetValue<string>(), bad, StringComparison.OrdinalIgnoreCase)
            && e["line"]!.GetValue<int>() == 3
            && e["message"]!.GetValue<string>().Length > 0);
    }

    [Fact]
    public void Build_without_assets_folder_fails_with_exit_code_1()
    {
        ScriptVerbs.BuilderFactory = () => throw new InvalidOperationException("Assets が無いときはビルドの用意をしない");

        var result = Run("script", "build");

        Assert.Equal(1, result.ExitCode);
        Assert.Contains("Assets", result.Error);
    }

    [Fact]
    public void Build_lists_the_test_dll_after_the_game_dll()
    {
        UseEngineStub();
        _project.Write("Game/Game.asmdef", "{}");
        _project.Write("Game/Game.cpp", "GAME_API int GameValue() { return 1; }\n");
        _project.Write("ATests/ATests.asmdef", """{ "testAssembly": true }""");
        _project.Write("ATests/ATests.cpp", "ATESTS_API int TestValue() { return 1; }\n");

        var result = Run("script", "build");

        Assert.True(result.ExitCode == 0, result.Error);
        var json = JsonNode.Parse(result.Output)!;
        Assert.True(json["ok"]!.GetValue<bool>(), result.Output);
        Assert.Equal(
            [
                Path.Combine(_project.Root, "Library", "ScriptAssemblies", "Game.dll"),
                Path.Combine(_project.Root, "Library", "TestAssemblies", "ATests.dll"),
            ],
            json["dlls"]!.AsArray().Select(d => d!.GetValue<string>()));
    }

    [Fact]
    public void Build_with_a_reference_to_a_test_assembly_reports_the_asmdef()
    {
        UseEngineStub();
        var asmdef = _project.Write("Game/Game.asmdef", """{ "references": ["GameTests"] }""");
        _project.Write("Game/Game.cpp", "GAME_API int GameValue() { return 1; }\n");
        _project.Write("GameTests/GameTests.asmdef", """{ "testAssembly": true }""");
        _project.Write("GameTests/GameTests.cpp", "GAMETESTS_API int TestValue() { return 1; }\n");

        var result = Run("script", "build");

        Assert.True(result.ExitCode == 0, result.Error);
        var json = JsonNode.Parse(result.Output)!;
        Assert.False(json["ok"]!.GetValue<bool>());
        var error = Assert.Single(json["errors"]!.AsArray())!;
        Assert.Equal(asmdef, error["file"]!.GetValue<string>(), ignoreCase: true);
        Assert.Equal(1, error["line"]!.GetValue<int>());
    }

    [Fact]
    public void Help_json_lists_script_build()
    {
        var result = Run("help", "--json");

        Assert.Equal(0, result.ExitCode);
        Assert.Contains(JsonNode.Parse(result.Output)!["commands"]!.AsArray(),
            c => (string?)c!["group"] == "script" && (string?)c["verb"] == "build");
    }
}
