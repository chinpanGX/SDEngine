using SDEngine.Editor.Core.Scripts;
using Xunit;

namespace SDEngine.Editor.Tests.Scripts;

/// <summary>スクリプトを asmdef で DLL に分け、参照の順に並べる。</summary>
public sealed class ScriptAssemblyGraphTests : IDisposable
{
    private readonly DirectoryInfo _dir = Directory.CreateTempSubdirectory("sd-asmdef");

    public void Dispose()
    {
        _dir.Delete(true);
    }

    [Fact]
    public void NoAsmdef_PutsEveryCppInAssemblyCpp()
    {
        Touch("Player.cpp");
        Touch("Player.h");
        Touch("Enemies/Slime.cpp");
        Touch("Enemies/Deep/Boss.cpp");

        var graph = ScriptAssemblyGraph.Load(_dir.FullName);

        Assert.Empty(graph.Errors);
        var asm = Assert.Single(graph.Assemblies);
        Assert.Equal("Assembly-Cpp", asm.Name);
        Assert.Null(asm.Asmdef);
        Assert.Equal(["Enemies/Deep/Boss.cpp", "Enemies/Slime.cpp", "Player.cpp"], Rel(asm.Sources));
        Assert.Equal(["Player.h"], Rel(asm.Headers));
        Assert.Empty(asm.References);
    }

    [Fact]
    public void NestedAsmdef_PutsEachCppInTheNearestAsmdef()
    {
        Touch("Main.cpp");
        Asmdef("Game/Game.asmdef", "Core");
        Touch("Game/GameRule.cpp");
        Touch("Game/GameRule.h");
        Touch("Game/Ui/Hud.cpp");
        Asmdef("Game/Core/Core.asmdef");
        Touch("Game/Core/Math.cpp");
        Touch("Game/Core/Deep/Vec.cpp");

        var graph = ScriptAssemblyGraph.Load(_dir.FullName);

        Assert.Empty(graph.Errors);
        var byName = graph.Assemblies.ToDictionary(a => a.Name);
        Assert.Equal(["Assembly-Cpp", "Core", "Game"], byName.Keys.Order(StringComparer.Ordinal));
        Assert.Equal(["Main.cpp"], Rel(byName["Assembly-Cpp"].Sources));
        Assert.Equal(["Game/GameRule.cpp", "Game/Ui/Hud.cpp"], Rel(byName["Game"].Sources));
        Assert.Equal(["Game/GameRule.h"], Rel(byName["Game"].Headers));
        Assert.Equal(["Game/Core/Deep/Vec.cpp", "Game/Core/Math.cpp"], Rel(byName["Core"].Sources));
        Assert.Equal(["Core"], byName["Game"].References);
        Assert.Equal(["Core", "Game"], byName["Assembly-Cpp"].References);
        Assert.Equal("GAME_API", byName["Game"].ApiMacro);
    }

    [Fact]
    public void ReferenceCycle_IsAnErrorNamingTheDlls()
    {
        Asmdef("A/Alpha.asmdef", "Beta");
        Asmdef("B/Beta.asmdef", "Gamma");
        Asmdef("C/Gamma.asmdef", "Alpha");
        Touch("A/a.cpp");

        var graph = ScriptAssemblyGraph.Load(_dir.FullName);

        var error = Assert.Single(graph.Errors);
        Assert.Contains("循環", error.Message);
        Assert.Contains("Alpha", error.Message);
        Assert.Contains("Beta", error.Message);
        Assert.Contains("Gamma", error.Message);
    }

    [Fact]
    public void DuplicateName_IsAnErrorNamingTheDll()
    {
        Asmdef("A/Shared.asmdef");
        Asmdef("B/Shared.asmdef");

        var graph = ScriptAssemblyGraph.Load(_dir.FullName);

        var error = Assert.Single(graph.Errors);
        Assert.Contains("重複", error.Message);
        Assert.Contains("Shared", error.Message);
    }

    [Fact]
    public void AsmdefNamedAssemblyCpp_IsADuplicateNameError()
    {
        Asmdef("A/Assembly-Cpp.asmdef");

        var graph = ScriptAssemblyGraph.Load(_dir.FullName);

        var error = Assert.Single(graph.Errors);
        Assert.Contains("Assembly-Cpp", error.Message);
    }

    [Fact]
    public void MissingReference_IsAnErrorNamingBothDlls()
    {
        Asmdef("A/Alpha.asmdef", "Nowhere");

        var graph = ScriptAssemblyGraph.Load(_dir.FullName);

        var error = Assert.Single(graph.Errors);
        Assert.Contains("Alpha", error.Message);
        Assert.Contains("Nowhere", error.Message);
        Assert.EndsWith("Alpha.asmdef", error.File);
    }

    [Fact]
    public void ReferenceToAssemblyCpp_IsAnError()
    {
        Asmdef("A/Alpha.asmdef", "Assembly-Cpp");

        var graph = ScriptAssemblyGraph.Load(_dir.FullName);

        var error = Assert.Single(graph.Errors);
        Assert.Contains("Alpha", error.Message);
        Assert.Contains("Assembly-Cpp", error.Message);
    }

    [Fact]
    public void BrokenJson_IsAnErrorOnThatFile()
    {
        Write("A/Alpha.asmdef", "{ \"references\": [1] }");

        var graph = ScriptAssemblyGraph.Load(_dir.FullName);

        var error = Assert.Single(graph.Errors);
        Assert.EndsWith("Alpha.asmdef", error.File);
    }

    [Fact]
    public void BuildOrder_PutsReferencedDllsFirst()
    {
        Touch("Main.cpp");
        Asmdef("App/App.asmdef", "Ui", "Core");
        Asmdef("Ui/Ui.asmdef", "Core");
        Asmdef("Core/Core.asmdef");
        Asmdef("Tools/Tools.asmdef");

        var graph = ScriptAssemblyGraph.Load(_dir.FullName);

        Assert.Empty(graph.Errors);
        var order = graph.Assemblies.Select(a => a.Name).ToList();
        Assert.Equal(5, order.Count);
        foreach (var asm in graph.Assemblies)
        {
            foreach (var reference in asm.References)
            {
                Assert.True(order.IndexOf(reference) < order.IndexOf(asm.Name), $"{reference} は {asm.Name} より先");
            }
        }

        Assert.Equal("Assembly-Cpp", order[^1]);
    }

    [Theory]
    [InlineData("Assembly-Cpp", "ASSEMBLY_CPP_API")]
    [InlineData("my.game 2", "MY_GAME_2_API")]
    [InlineData("Core", "CORE_API")]
    public void ApiMacroName_UppercasesAndReplacesNonAlnum(string dll, string expected)
    {
        Assert.Equal(expected, ApiMacroName.For(dll));
    }

    [Theory]
    [InlineData("""{ "testAssembly": true }""", true)]
    [InlineData("""{ "testAssembly": true, "references": [] }""", true)]
    [InlineData("""{ "testAssembly": false }""", false)]
    [InlineData("""{ "testAssembly": null }""", false)]
    [InlineData("""{ "references": [] }""", false)]
    [InlineData("", false)]
    public void TestAssemblyKey_IsReadAndDefaultsToFalse(string json, bool expected)
    {
        Write("A/Alpha.asmdef", json);

        var graph = ScriptAssemblyGraph.Load(_dir.FullName);

        Assert.Empty(graph.Errors);
        Assert.Equal(expected, Assert.Single(graph.Assemblies).IsTestAssembly);
    }

    [Theory]
    [InlineData("""{ "testAssembly": "true" }""")]
    [InlineData("""{ "testAssembly": 1 }""")]
    public void TestAssemblyKey_ThatIsNotABoolean_IsAnErrorOnThatFile(string json)
    {
        Write("A/Alpha.asmdef", json);

        var error = Assert.Single(ScriptAssemblyGraph.Load(_dir.FullName).Errors);

        Assert.EndsWith("Alpha.asmdef", error.File);
        Assert.Contains("testAssembly", error.Message);
    }

    [Fact]
    public void ReferenceFromGameToTestAssembly_IsAnErrorOnLine1OfTheReferencingAsmdef()
    {
        Asmdef("A/Alpha.asmdef", "AlphaTests");
        Write("T/AlphaTests.asmdef", """{ "testAssembly": true }""");

        var error = Assert.Single(ScriptAssemblyGraph.Load(_dir.FullName).Errors);

        Assert.EndsWith("Alpha.asmdef", error.File);
        Assert.Equal(1, error.Line);
        Assert.Contains("'Alpha'", error.Message);
        Assert.Contains("'AlphaTests'", error.Message);
    }

    [Fact]
    public void ReferenceFromTestAssembly_ToGameAssembly_IsAllowed()
    {
        Asmdef("A/Alpha.asmdef");
        Write("T/AlphaTests.asmdef", """{ "testAssembly": true, "references": ["Alpha"] }""");

        var graph = ScriptAssemblyGraph.Load(_dir.FullName);

        Assert.Empty(graph.Errors);
        Assert.Equal(["Alpha"], graph.Assemblies.Single(a => a.Name == "AlphaTests").References);
    }

    [Fact]
    public void AssemblyCpp_DoesNotReferenceTestAssemblies()
    {
        Touch("Main.cpp");
        Asmdef("A/Alpha.asmdef");
        Write("T/AlphaTests.asmdef", """{ "testAssembly": true }""");

        var graph = ScriptAssemblyGraph.Load(_dir.FullName);

        Assert.Empty(graph.Errors);
        var main = graph.Assemblies.Single(a => a.Name == "Assembly-Cpp");
        Assert.Equal(["Alpha"], main.References);
        Assert.False(main.IsTestAssembly);
    }

    [Fact]
    public void TestAssembly_MayReferenceAssemblyCpp_AndIsBuiltAfterIt()
    {
        Touch("Main.cpp");
        Asmdef("A/Alpha.asmdef");
        Write("T/AlphaTests.asmdef", """{ "testAssembly": true, "references": ["Alpha", "Assembly-Cpp"] }""");

        var graph = ScriptAssemblyGraph.Load(_dir.FullName);

        Assert.Empty(graph.Errors);
        Assert.Equal(["Alpha", "Assembly-Cpp", "AlphaTests"], graph.Assemblies.Select(a => a.Name));
        Assert.Equal(["Alpha", "Assembly-Cpp"], graph.Assemblies[2].References);
    }

    [Fact]
    public void ReferenceFromTestAssembly_ToAMissingAssemblyCpp_IsAnError()
    {
        Write("T/AlphaTests.asmdef", """{ "testAssembly": true, "references": ["Assembly-Cpp"] }""");

        var error = Assert.Single(ScriptAssemblyGraph.Load(_dir.FullName).Errors);

        Assert.EndsWith("AlphaTests.asmdef", error.File);
        Assert.Equal(0, error.Line);
        Assert.Contains("'Assembly-Cpp'", error.Message);
    }

    [Fact]
    public void TestAssembly_MayReferenceAnotherTestAssembly()
    {
        Write("H/Helpers.asmdef", """{ "testAssembly": true }""");
        Write("T/AlphaTests.asmdef", """{ "testAssembly": true, "references": ["Helpers"] }""");

        var graph = ScriptAssemblyGraph.Load(_dir.FullName);

        Assert.Empty(graph.Errors);
        Assert.Equal(["Helpers"], graph.Assemblies.Single(a => a.Name == "AlphaTests").References);
    }

    private void Touch(string relative)
    {
        Write(relative, "");
    }

    private void Asmdef(string relative, params string[] references)
    {
        var items = string.Join(", ", references.Select(r => $"\"{r}\""));
        Write(relative, $"{{ \"references\": [{items}] }}");
    }

    private void Write(string relative, string text)
    {
        var path = Path.Combine(_dir.FullName, relative);
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        File.WriteAllText(path, text);
    }

    private string[] Rel(IEnumerable<string> paths)
    {
        return paths.Select(p => Path.GetRelativePath(_dir.FullName, p).Replace('\\', '/')).ToArray();
    }
}
