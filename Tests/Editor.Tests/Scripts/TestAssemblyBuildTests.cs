using System.Text.Json;
using SDEngine.Editor.Core.Scripts;
using Xunit;

namespace SDEngine.Editor.Tests.Scripts;

/// <summary>テスト用のアセンブリの DLL を、ゲームの DLL とは別のフォルダにビルドする。</summary>
public sealed class TestAssemblyBuildTests : IDisposable
{
    private const string TestAsmdef = """{ "testAssembly": true, "references": ["Game"] }""";
    private const string GameAsmdefOfTests = """{ "testAssembly": false, "references": ["Game"] }""";
    private const string TestMacro = "/DSDENGINE_TEST_ASSEMBLY";

    private readonly ScriptTestProject _project = new();
    private ScriptBuilder? _builder;

    public void Dispose()
    {
        _project.Dispose();
    }

    private string TestOutputDir => Path.Combine(_project.Root, "Library", "TestAssemblies");

    [Fact]
    public void Build_PutsTheTestDllOnlyInTestAssemblies()
    {
        WriteProject(TestAsmdef);

        Assert.Empty(Build().Errors);

        Assert.True(File.Exists(Path.Combine(TestOutputDir, "GameTests.dll")));
        Assert.True(File.Exists(Path.Combine(_project.OutputDir, "Game.dll")));
        Assert.False(File.Exists(Path.Combine(_project.OutputDir, "GameTests.dll")));
        Assert.False(File.Exists(Path.Combine(TestOutputDir, "Game.dll")));
    }

    [Fact]
    public void Build_DefinesTheTestMacroOnlyForTheTestAssembly()
    {
        WriteProject(TestAsmdef);

        Assert.Empty(Build().Errors);

        var commands = ReadCompileCommands();
        Assert.Equal(["GameRule.cpp", "GameRuleTests.cpp"], commands.Keys.Order(StringComparer.Ordinal));
        Assert.Single(commands["GameRuleTests.cpp"], a => a == TestMacro);
        Assert.DoesNotContain(TestMacro, commands["GameRule.cpp"]);
        var obj = Path.Combine(TestOutputDir, "obj", "Debug", "GameTests", "GameTests", "GameRuleTests.obj");
        Assert.Contains("/Fo" + obj, commands["GameRuleTests.cpp"], StringComparer.OrdinalIgnoreCase);
        Assert.True(File.Exists(obj));
    }

    [Fact]
    public void Build_AfterTogglingTestAssembly_RemovesTheOldDll()
    {
        WriteProject(GameAsmdefOfTests);
        Assert.Empty(Build().Errors);
        AssertGameTestsOutputIsOnlyIn(_project.OutputDir, TestOutputDir);

        _project.Write("GameTests/GameTests.asmdef", TestAsmdef);
        Assert.Empty(Build().Errors);
        AssertGameTestsOutputIsOnlyIn(TestOutputDir, _project.OutputDir);

        _project.Write("GameTests/GameTests.asmdef", GameAsmdefOfTests);
        Assert.Empty(Build().Errors);
        AssertGameTestsOutputIsOnlyIn(_project.OutputDir, TestOutputDir);
    }

    [Fact]
    public void Build_WithAssemblyCppAndATestAssembly_Succeeds()
    {
        WriteProject(TestAsmdef);
        _project.Write("Main.cpp", "int MainValue() { return 1; }\n");

        Assert.Empty(Build().Errors);

        Assert.DoesNotContain(TestMacro, ReadCompileCommands()["Main.cpp"]);
    }

    [Fact]
    public void Build_LinksATestAssemblyToAssemblyCpp()
    {
        _project.Write("Main/MainRule.h", "#pragma once\nASSEMBLY_CPP_API int MainRuleValue();\n");
        _project.Write("Main/MainRule.cpp", "#include \"MainRule.h\"\nint MainRuleValue() { return 7; }\n");
        _project.Write("MainTests/MainTests.asmdef", """{ "testAssembly": true, "references": ["Assembly-Cpp"] }""");
        _project.Write("MainTests/MainRuleTests.cpp",
            "#include \"../Main/MainRule.h\"\nMAINTESTS_API int MainRuleTestValue() { return MainRuleValue(); }\n");

        Assert.Empty(Build().Errors);

        Assert.True(File.Exists(Path.Combine(TestOutputDir, "MainTests.dll")));
    }

    [Fact]
    public void Build_AfterDeletingAnAssembly_RemovesItsDll()
    {
        WriteProject(TestAsmdef);
        Assert.Empty(Build().Errors);

        Directory.Delete(Path.Combine(_project.AssetsDir, "GameTests"), recursive: true);
        Assert.Empty(Build().Errors);
        Assert.False(File.Exists(Path.Combine(TestOutputDir, "GameTests.dll")));
        Assert.False(File.Exists(Path.Combine(TestOutputDir, "GameTests.lib")));
        Assert.True(File.Exists(Path.Combine(_project.OutputDir, "Game.dll")));

        Directory.Delete(Path.Combine(_project.AssetsDir, "Game"), recursive: true);
        Assert.Empty(Build().Errors);
        Assert.False(File.Exists(Path.Combine(_project.OutputDir, "Game.dll")));
        Assert.False(File.Exists(Path.Combine(_project.OutputDir, "Game.lib")));
    }

    private static void AssertGameTestsOutputIsOnlyIn(string expectedDir, string otherDir)
    {
        foreach (var name in new[] { "GameTests.dll", "GameTests.lib" })
        {
            Assert.True(File.Exists(Path.Combine(expectedDir, name)), name);
            Assert.False(File.Exists(Path.Combine(otherDir, name)), name);
        }
    }

    private void WriteProject(string testsAsmdef)
    {
        _project.Write("Game/Game.asmdef", "{}");
        _project.Write("Game/GameRule.h", "#pragma once\nGAME_API int GameRuleValue();\n");
        _project.Write("Game/GameRule.cpp", "#include \"GameRule.h\"\nint GameRuleValue() { return 7; }\n");
        _project.Write("GameTests/GameTests.asmdef", testsAsmdef);
        _project.Write("GameTests/GameRuleTests.cpp",
            "#include \"../Game/GameRule.h\"\nGAMETESTS_API int GameRuleTestValue() { return GameRuleValue(); }\n");
    }

    // 偽のエンジンを作るのは遅いので、1 つのテストの中のビルドで使い回す。
    private ScriptBuildResult Build()
    {
        _builder ??= new ScriptBuilder(ScriptTestProject.Locator, _project.CreateEngineStub());
        return _builder.Build(_project.Root);
    }

    /// <summary>compile_commands.json を、.cpp のファイル名から cl.exe の引数への表にして返す。</summary>
    private Dictionary<string, List<string>> ReadCompileCommands()
    {
        using var document = JsonDocument.Parse(File.ReadAllText(Path.Combine(_project.Root, "compile_commands.json")));
        return document.RootElement.EnumerateArray().ToDictionary(
            e => Path.GetFileName(e.GetProperty("file").GetString()!),
            e => e.GetProperty("arguments").EnumerateArray().Select(a => a.GetString()!).ToList());
    }
}
