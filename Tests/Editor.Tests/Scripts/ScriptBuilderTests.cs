using SDEngine.Editor.Core.Scripts;
using Xunit;

namespace SDEngine.Editor.Tests.Scripts;

/// <summary>スクリプトを cl.exe と link.exe でビルドし、変わったものだけをコンパイルし直す。</summary>
public sealed class ScriptBuilderTests : IDisposable
{
    private const string HealthHeader = """
        #pragma once
        struct Health
        {
            float value = 100.0f;
        };
        """;

    private const string HealthSource = """
        #include "Health.h"
        #include "SDEngineStub.h"

        ASSEMBLY_CPP_API float HealthDefault()
        {
            return Health{}.value + static_cast<float>(SdEngineStubVersion());
        }
        """;

    private const string RegenHeader = """
        #pragma once
        constexpr float RegenPerSecond = 1.0f;
        """;

    private const string RegenSystemSource = """
        #include "Health.h"
        #include "Regen.h"

        class RegenSystem
        {
        public:
            void Update(Health& health, float deltaTime) { health.value += RegenPerSecond * deltaTime; }
        };

        ASSEMBLY_CPP_API void RegenTick(Health& health)
        {
            RegenSystem{}.Update(health, 1.0f);
        }
        """;

    private readonly ScriptTestProject _project = new();

    public void Dispose()
    {
        _project.Dispose();
    }

    [Fact]
    public void ComponentAndSystem_BuildsAssemblyCppDll()
    {
        WriteComponentAndSystem();

        var result = Build();

        Assert.Empty(result.Errors);
        Assert.True(result.Succeeded);
        Assert.True(File.Exists(Path.Combine(_project.OutputDir, "Assembly-Cpp.dll")));
    }

    [Fact]
    public void TypeError_ReportsFileAndLineOfTheError()
    {
        WriteComponentAndSystem();
        var bad = _project.Write("Bad.cpp", """
            int Bad()
            {
                int value = "text";
                return value;
            }
            """);

        var result = Build();

        Assert.False(result.Succeeded);
        Assert.Contains(result.Errors,
            e => string.Equals(e.File, bad, StringComparison.OrdinalIgnoreCase) && e.Line == 3);
        Assert.False(File.Exists(Path.Combine(_project.OutputDir, "Assembly-Cpp.dll")));
    }

    [Fact]
    public void Rebuild_CompilesOnlySourcesAffectedByChanges()
    {
        WriteComponentAndSystem();
        var env = _project.CreateEngineStub();
        var builder = new ScriptBuilder(ScriptTestProject.Locator, env);
        var first = builder.Build(_project.Root);
        Assert.Empty(first.Errors);
        Assert.Equal(2, first.CompiledSources.Count);

        var unchanged = builder.Build(_project.Root);

        Assert.Empty(unchanged.Errors);
        Assert.Empty(unchanged.CompiledSources);

        var regenSystem = Path.Combine(_project.AssetsDir, "RegenSystem.cpp");
        _project.Write("Regen.h", RegenHeader + "\nconstexpr float RegenLimit = 200.0f;\n");

        var afterHeader = builder.Build(_project.Root);

        Assert.Empty(afterHeader.Errors);
        var compiled = Assert.Single(afterHeader.CompiledSources);
        Assert.Equal(regenSystem, compiled, StringComparer.OrdinalIgnoreCase);
    }

    [Fact]
    public void SwitchingConfiguration_RelinksDllForTheCurrentConfiguration()
    {
        WriteComponentAndSystem();
        var debugEnv = _project.CreateEngineStub();
        var releaseEnv = new ScriptBuildEnvironment(debugEnv.IncludeDirectories, debugEnv.EngineLibrary, ScriptBuildConfiguration.Release);
        var debug = new ScriptBuilder(ScriptTestProject.Locator, debugEnv);
        var release = new ScriptBuilder(ScriptTestProject.Locator, releaseEnv);
        var dll = Path.Combine(_project.OutputDir, "Assembly-Cpp.dll");

        Assert.Empty(debug.Build(_project.Root).Errors);
        Assert.True(ImportsDebugRuntime(dll));
        Assert.Empty(release.Build(_project.Root).Errors);
        Assert.False(ImportsDebugRuntime(dll));

        var again = debug.Build(_project.Root);

        Assert.Empty(again.Errors);
        // obj は構成ごとに残っているので、コンパイルはしない。リンクだけをやり直す。
        Assert.Empty(again.CompiledSources);
        Assert.True(ImportsDebugRuntime(dll));
    }

    [Fact]
    public void ChangedEngineAbiStamp_RecompilesAllSources()
    {
        WriteComponentAndSystem();
        var builder = new ScriptBuilder(ScriptTestProject.Locator, _project.CreateEngineStub("0000000000000001"));
        var first = builder.Build(_project.Root);
        Assert.Empty(first.Errors);

        _project.CreateEngineStub("0000000000000002");
        var again = builder.Build(_project.Root);

        Assert.Empty(again.Errors);
        // 古いエンジンのヘッダで作った obj に、新しい印を付けない。
        Assert.Equal(first.CompiledSources.Count, again.CompiledSources.Count);
    }

    [Fact]
    public void MissingBuildTools_ReportsOneError()
    {
        WriteComponentAndSystem();
        var vswhere = Path.Combine(_project.Root, "NoVswhere", "vswhere.exe");
        var env = new ScriptBuildEnvironment([], Path.Combine(_project.Root, "SDEngine.lib"), ScriptBuildConfiguration.Debug);
        var builder = new ScriptBuilder(new VswhereBuildToolsLocator(vswhere), env);

        var result = builder.Build(_project.Root);

        Assert.False(result.Succeeded);
        var error = Assert.Single(result.Errors);
        Assert.Contains("Visual Studio Build Tools", error.Message);
    }

    [Fact]
    public void CompilerOutputParser_ReadsFileLineAndMessage()
    {
        const string output = """
            Bad.cpp
            C:\p\Assets\Bad.cpp(3,17): error C2440: 'initializing': cannot convert
            C:\p\Assets\Bad.h(12): fatal error C1083: cannot open include file
            C:\p\Assets\Ok.cpp(4): warning C4100: unused
            Health.obj : error LNK2019: unresolved external symbol
            LINK : fatal error LNK1181: cannot open input file 'x.lib'
            """;

        var errors = CompilerOutputParser.Parse(output);

        Assert.Equal(
            [
                new ScriptBuildError(@"C:\p\Assets\Bad.cpp", 3, "error C2440: 'initializing': cannot convert"),
                new ScriptBuildError(@"C:\p\Assets\Bad.h", 12, "fatal error C1083: cannot open include file"),
                new ScriptBuildError("Health.obj", 0, "error LNK2019: unresolved external symbol"),
                new ScriptBuildError("", 0, "fatal error LNK1181: cannot open input file 'x.lib'"),
            ],
            errors);
    }

    private ScriptBuildResult Build()
    {
        var builder = new ScriptBuilder(ScriptTestProject.Locator, _project.CreateEngineStub());
        return builder.Build(_project.Root);
    }

    /// <summary>Debug の DLL だけが、デバッグ用の CRT（名前の終わりが D）をインポートする。</summary>
    private static bool ImportsDebugRuntime(string dll)
        => System.Text.Encoding.Latin1.GetString(File.ReadAllBytes(dll))
            .Contains("VCRUNTIME140D.dll", StringComparison.OrdinalIgnoreCase);

    private void WriteComponentAndSystem()
    {
        _project.Write("Health.h", HealthHeader);
        _project.Write("Health.cpp", HealthSource);
        _project.Write("Regen.h", RegenHeader);
        _project.Write("RegenSystem.cpp", RegenSystemSource);
    }
}
