using SDEngine.Editor.Core.Scripts;
using Xunit;

namespace SDEngine.Editor.Tests.Scripts;

/// <summary>配るエディタの一式の中のヘッダと SDEngine.lib で、スクリプトをビルドする。</summary>
public sealed class ScriptBuildPackageTests : IDisposable
{
    private readonly ScriptTestProject _project = new();

    public void Dispose()
    {
        _project.Dispose();
    }

    [Fact]
    public void FromPackage_UsesIncludeFolderAndEngineLibraryOfThePackage()
    {
        var package = Path.Combine(_project.Root, "Package");

        var environment = ScriptBuildEnvironment.FromPackage(package);

        Assert.Equal([Path.Combine(package, "include")], environment.IncludeDirectories);
        Assert.Equal(Path.Combine(package, "SDEngine.lib"), environment.EngineLibrary);
        Assert.Equal(ScriptBuildConfiguration.Release, environment.Configuration);
        Assert.False(ScriptBuildEnvironment.IsPackage(package));
    }

    [Fact]
    public void PackageDirectory_BuildsScriptsOfTemporaryProject()
    {
        var package = CreatePackage();
        _project.Write("Health.cpp", """
            #include "SDEngineStub.h"

            ASSEMBLY_CPP_API int HealthVersion()
            {
                return SdEngineStubVersion();
            }
            """);

        var builder = new ScriptBuilder(
            ScriptTestProject.Locator, ScriptBuildEnvironment.FromPackage(package, ScriptBuildConfiguration.Debug));
        var result = builder.Build(_project.Root);

        Assert.Empty(result.Errors);
        Assert.True(result.Succeeded);
        Assert.True(File.Exists(Path.Combine(_project.OutputDir, "Assembly-Cpp.dll")));
    }

    // 本物の一式を作るとエンジンの Release のビルドが要って遅いので、偽のエンジンを一式と同じ並びに置く。
    private string CreatePackage()
    {
        var stub = _project.CreateEngineStub();
        var package = Path.Combine(_project.Root, "Package");
        var include = Path.Combine(package, "include");
        Directory.CreateDirectory(include);
        File.Copy(Path.Combine(stub.IncludeDirectories[0], ScriptTestProject.EngineHeaderName),
            Path.Combine(include, ScriptTestProject.EngineHeaderName));
        File.Copy(stub.EngineLibrary, Path.Combine(package, "SDEngine.lib"));
        Assert.True(ScriptBuildEnvironment.IsPackage(package));
        return package;
    }
}
