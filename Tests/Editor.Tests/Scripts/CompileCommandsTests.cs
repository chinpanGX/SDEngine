using System.Text.Json;
using SDEngine.Editor.Core.Scripts;
using Xunit;

namespace SDEngine.Editor.Tests.Scripts;

/// <summary>スクリプトのビルドが、clangd の補完のために、cl.exe に渡した引数を compile_commands.json に書く。</summary>
public sealed class CompileCommandsTests : IDisposable
{
    private readonly ScriptTestProject _project = new();

    public void Dispose()
    {
        _project.Dispose();
    }

    [Fact]
    public void Build_WritesEveryScriptSourceOnce()
    {
        var sources = WriteSources();

        var result = Build();

        Assert.Empty(result.Errors);
        var files = ReadEntries().Select(e => e.GetProperty("file").GetString()).ToList();
        Assert.Equal(sources.Order(StringComparer.OrdinalIgnoreCase), files.Order(StringComparer.OrdinalIgnoreCase));
    }

    [Fact]
    public void Build_ArgumentsMatchTheClCommandLine()
    {
        var sources = WriteSources();
        var environment = _project.CreateEngineStub();
        var tools = ScriptTestProject.Locator.Locate()!;

        var result = new ScriptBuilder(ScriptTestProject.Locator, environment).Build(_project.Root);

        Assert.Empty(result.Errors);
        var assembly = ScriptAssemblyGraph.Load(_project.AssetsDir).Assemblies.Single(a => a.Sources.Count > 0);
        var common = new ScriptCompiler(tools, environment).CompileArguments(assembly);
        var objDir = Path.Combine(_project.OutputDir, "obj", "Debug", assembly.Name);
        var entries = ReadEntries();
        foreach (var source in sources)
        {
            var entry = entries.Single(e => string.Equals(e.GetProperty("file").GetString(), source, StringComparison.OrdinalIgnoreCase));
            var relative = Path.GetRelativePath(_project.AssetsDir, source);
            var obj = Path.Combine(objDir, Path.ChangeExtension(relative, ".obj"));
            string[] expected =
            [
                tools.ClPath, .. common, "/Fo" + obj, "/sourceDependencies", Path.Combine(objDir, relative + ".json"), source,
            ];
            Assert.Equal(expected, entry.GetProperty("arguments").EnumerateArray().Select(a => a.GetString()!));
            Assert.Equal(_project.Root, entry.GetProperty("directory").GetString());
            // cl.exe が、この引数の /Fo の先に obj を作ったことで、実際に渡した引数であることを確かめる。
            Assert.True(File.Exists(obj), obj);
        }
    }

    [Fact]
    public void Build_KeepsSourcesThatWereNotRecompiled()
    {
        var sources = WriteSources();
        var environment = _project.CreateEngineStub();
        var builder = new ScriptBuilder(ScriptTestProject.Locator, environment);
        Assert.Empty(builder.Build(_project.Root).Errors);
        var first = File.ReadAllText(CompileCommandsPath);

        var second = builder.Build(_project.Root);

        Assert.Empty(second.Errors);
        Assert.Empty(second.CompiledSources);
        Assert.Equal(first, File.ReadAllText(CompileCommandsPath));
        Assert.Equal(sources.Count, ReadEntries().Count);
    }

    private string CompileCommandsPath => Path.Combine(_project.Root, "compile_commands.json");

    private List<string> WriteSources()
    {
        _project.Write("Health.h", "#pragma once\nstruct Health { float value = 100.0f; };\n");
        return
        [
            _project.Write("Health.cpp", "#include \"Health.h\"\nASSEMBLY_CPP_API float HealthDefault() { return Health{}.value; }\n"),
            _project.Write("Systems/Regen.cpp", "#include \"../Health.h\"\nASSEMBLY_CPP_API void Regen(Health& h) { h.value += 1.0f; }\n"),
        ];
    }

    private ScriptBuildResult Build()
        => new ScriptBuilder(ScriptTestProject.Locator, _project.CreateEngineStub()).Build(_project.Root);

    private List<JsonElement> ReadEntries()
    {
        using var document = JsonDocument.Parse(File.ReadAllText(CompileCommandsPath));
        return document.RootElement.EnumerateArray().Select(e => e.Clone()).ToList();
    }
}
