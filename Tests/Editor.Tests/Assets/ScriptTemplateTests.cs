using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Scripts;
using SDEngine.Editor.Tests.Scripts;
using Xunit;

namespace SDEngine.Editor.Tests.Assets;

// Project の Create > Script の雛形。作ったファイルが本物のエンジンのヘッダで警告なしにビルドでき、
// 同じ名前があるときは空白なしの番号を足して、ファイルの名前と型の名前をそろえる。
public sealed class ScriptTemplateTests : IDisposable
{
    private const string Folder = "Assets/Scripts";

    private readonly AssetProject _files = new();
    private readonly AssetFactory _factory;

    public ScriptTemplateTests()
    {
        _files.MakeFolder(Folder);
        _factory = new AssetFactory(_files.Database, SampleScenes.LoadSchema());
    }

    public void Dispose()
    {
        _files.Dispose();
    }

    [Fact]
    public void ComponentAndSystem_DefaultNames_CreateExpectedFiles()
    {
        var component = _factory.Create(AssetKind.ScriptComponent, Folder);
        var system = _factory.Create(AssetKind.ScriptSystem, Folder);

        Assert.Equal(Folder + "/NewComponent.h", component.Path);
        Assert.True(File.Exists(_files.Full(Folder + "/NewComponent.cpp")));
        Assert.True(File.Exists(_files.Full(Folder + "/NewComponent.h.meta")));
        Assert.True(File.Exists(_files.Full(Folder + "/NewComponent.cpp.meta")));
        Assert.Equal(Folder + "/NewSystem.cpp", system.Path);
        Assert.True(File.Exists(_files.Full(Folder + "/NewSystem.cpp.meta")));
        Assert.False(File.Exists(_files.Full(Folder + "/NewSystem.h")));
    }

    [Fact]
    public void ComponentAndSystem_BuildWithoutWarnings()
    {
        _factory.Create(AssetKind.ScriptComponent, Folder);
        _factory.Create(AssetKind.ScriptSystem, Folder);
        var environment = EngineEnvironment();

        var result = new ScriptBuilder(ScriptTestProject.Locator, environment).Build(_files.Root);

        Assert.Empty(result.Errors);
        Assert.Equal(2, result.CompiledSources.Count);
        Assert.Empty(CompileAndLinkWarnings(environment));
    }

    [Theory]
    [InlineData(AssetKind.ScriptComponent, "NewComponent")]
    [InlineData(AssetKind.ScriptSystem, "NewSystem")]
    public void SameNameExists_AddsNumberWithoutSpace_AndTypeNameMatchesFile(AssetKind kind, string baseName)
    {
        _factory.Create(kind, Folder);

        var second = _factory.Create(kind, Folder);

        var name = baseName + "1";
        Assert.Equal(name, Path.GetFileNameWithoutExtension(second.Path));
        var source = File.ReadAllText(_files.Full($"{Folder}/{name}.cpp"));
        Assert.Contains($"({name},", source);
        Assert.DoesNotContain(baseName + ",", source);
        if (kind == AssetKind.ScriptComponent)
        {
            Assert.Contains($"struct {name}\n", File.ReadAllText(_files.Full($"{Folder}/{name}.h")));
            Assert.Contains($"#include \"{name}.h\"", source);
        }
        else
        {
            Assert.Contains($"struct {name} final", source);
        }
    }

    [Fact]
    public void HeaderOfOtherKindExists_SystemSkipsThatName()
    {
        // System の型がコンポーネントの型とぶつからないよう、.h と .cpp のどちらがあっても番号を足す。
        _files.Write(Folder + "/NewSystem.h", "#pragma once\n");

        var system = _factory.Create(AssetKind.ScriptSystem, Folder);

        Assert.Equal(Folder + "/NewSystem1.cpp", system.Path);
    }

    [Theory]
    [InlineData("Player Health", "PlayerHealth")]
    [InlineData("2D-Mover", "_2DMover")]
    [InlineData("体力", "NewComponent")]
    public void GivenName_BecomesCppIdentifier(string given, string expected)
    {
        var created = _factory.Create(AssetKind.ScriptComponent, Folder, given);

        Assert.Equal($"{Folder}/{expected}.h", created.Path);
        Assert.Contains($"struct {expected}\n", File.ReadAllText(_files.Full(created.Path)));
    }

    [Fact]
    public void OtherKinds_KeepSpaceBeforeNumber()
    {
        _factory.Create(AssetKind.Material, Folder);

        var second = _factory.Create(AssetKind.Material, Folder);

        Assert.Equal(Folder + "/New Material 1.mat", second.Path);
    }

    // 雛形は本物のエンジンのヘッダ（Runtime/）と、ビルド済みの SDEngine.lib でビルドする。偽のエンジンでは登録のマクロが無い。
    private static ScriptBuildEnvironment EngineEnvironment()
    {
        var root = RepositoryRoot();
        var library = Path.Combine(root, "Build", "lib", "Debug", "SDEngine.lib");
        if (!File.Exists(library))
        {
            throw new InvalidOperationException($"このテストには、Debug でビルドした {library} が要ります。");
        }
        string[] includes =
        [
            Path.Combine(root, "Runtime"),
            Path.Combine(root, "External", "json", "single_include"),
            Path.Combine(root, "External", "entt", "src"),
        ];
        return new ScriptBuildEnvironment(includes, library, ScriptBuildConfiguration.Debug);
    }

    private static string RepositoryRoot()
    {
        for (var dir = new DirectoryInfo(AppContext.BaseDirectory); dir is not null; dir = dir.Parent)
        {
            if (File.Exists(Path.Combine(dir.FullName, "Runtime", "Scene", "ComponentRegistration.h")))
            {
                return dir.FullName;
            }
        }
        throw new InvalidOperationException("リポジトリの根（Runtime/）が見つかりません。");
    }

    // ScriptBuilder は警告を返さないので、同じ引数でコンパイルとリンクをやり直し、出力の警告の行を集める。
    private List<string> CompileAndLinkWarnings(ScriptBuildEnvironment environment)
    {
        var tools = ScriptTestProject.Locator.Locate() ?? throw new InvalidOperationException("Build Tools が見つかりません。");
        var compiler = new ScriptCompiler(tools, environment);
        var work = Path.Combine(_files.Root, "WarningCheck");
        Directory.CreateDirectory(work);
        var warnings = new List<string>();
        foreach (var assembly in ScriptAssemblyGraph.Load(Path.Combine(_files.Root, "Assets")).Assemblies)
        {
            var objects = new List<string>();
            foreach (var source in assembly.Sources)
            {
                var obj = Path.Combine(work, Path.GetFileNameWithoutExtension(source) + ".obj");
                var compiled = compiler.Compile(assembly, source, obj, obj + ".json");
                Assert.True(compiled.ExitCode == 0, compiled.Output);
                warnings.AddRange(WarningLines(compiled.Output));
                objects.Add(obj);
            }
            var linked = compiler.Link(compiler.LinkArguments(
                Path.Combine(work, assembly.Name + ".dll"), Path.Combine(work, assembly.Name + ".lib"), objects, []));
            Assert.True(linked.ExitCode == 0, linked.Output);
            warnings.AddRange(WarningLines(linked.Output));
        }
        return warnings;
    }

    private static IEnumerable<string> WarningLines(string output)
        => output.Split('\n').Where(line => line.Contains("warning", StringComparison.OrdinalIgnoreCase));
}
