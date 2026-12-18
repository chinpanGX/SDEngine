using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Scripts;
using Xunit;

namespace SDEngine.Editor.Tests.Scripts;

/// <summary>
/// スクリプトのビルドのあとに、プロジェクトの schema.json を書かせ、エディタの schema.json と合わせて読む。
/// Runtime.exe は起こさず、起こすところを差し替えて、同じ形のファイルを書く
/// （Runtime.exe が書く中身は、C++ のテストが確かめる）。
/// </summary>
public sealed class ScriptSchemaTests : IDisposable
{
    private const string RuntimeExe = @"C:\Engine\Runtime.exe";

    private const string HealthHeader = """
        #pragma once
        struct Health
        {
            float value = 100.0f;
            float regenPerSecond = 1.0f;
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

    private static readonly string s_builtinPath = Path.Combine(RepoFile.Root, "Editor", "Editor.Core", "Protocol", "schema.json");

    private readonly ScriptTestProject _project = new();
    private readonly List<(string Exe, IReadOnlyList<string> Arguments)> _runs = [];

    public void Dispose()
    {
        _project.Dispose();
    }

    [Fact]
    public void A_successful_build_writes_the_script_types_to_the_project_schema()
    {
        WriteHealth(HealthSource);

        var result = Build(WriteSample);

        Assert.True(result.Succeeded, string.Join('\n', result.Errors.Select(e => e.Message)));
        var (exe, arguments) = Assert.Single(_runs);
        Assert.Equal(RuntimeExe, exe);
        var schemaPath = Path.Combine(_project.OutputDir, "schema.json");
        Assert.Equal(["--project-dir", _project.Root, "--emit-script-schema", schemaPath], arguments);

        var schema = SchemaDocument.Parse(File.ReadAllText(schemaPath));
        var health = Assert.Single(schema.Components);
        Assert.Equal(ScriptSchemaSample.TypeName, health.TypeName);
        Assert.Equal(ScriptSchemaSample.FieldNames, health.Fields.Select(field => field.Name));
    }

    [Fact]
    public void A_failed_build_does_not_write_the_schema()
    {
        WriteHealth("this is not C++\n");

        var result = Build(WriteSample);

        Assert.False(result.Succeeded);
        Assert.Empty(_runs);
        Assert.False(File.Exists(Path.Combine(_project.OutputDir, "schema.json")));
    }

    [Fact]
    public void A_runtime_that_fails_to_write_the_schema_fails_the_build_with_its_output()
    {
        WriteHealth(HealthSource);

        var result = Build(_ => new ToolResult(1, "[ERROR] フォルダを作れない"));

        var error = Assert.Single(result.Errors);
        Assert.Contains("フォルダを作れない", error.Message);
    }

    [Fact]
    public void Load_adds_the_script_types_of_the_project_to_the_editor_schema()
    {
        ScriptSchemaSample.WriteTo(_project.Root);
        var builtin = SchemaDocument.Parse(File.ReadAllText(s_builtinPath));

        var merged = SchemaDocument.Load(s_builtinPath, _project.Root);

        Assert.Equal(builtin.Components.Count + 1, merged.Components.Count);
        Assert.NotNull(merged.FindComponent("Transform"));
        var health = merged.FindComponent(ScriptSchemaSample.TypeName);
        Assert.NotNull(health);
        Assert.Equal(ScriptSchemaSample.FieldNames, health.Fields.Select(field => field.Name));
        Assert.Equal(builtin.SchemaHash, merged.SchemaHash);
    }

    [Fact]
    public void Load_without_a_project_schema_reads_only_the_editor_schema()
    {
        var builtin = SchemaDocument.Parse(File.ReadAllText(s_builtinPath));

        Assert.Equal(builtin.Components.Count, SchemaDocument.Load(s_builtinPath, _project.Root).Components.Count);
        Assert.Equal(builtin.Components.Count, SchemaDocument.Load(s_builtinPath, null).Components.Count);
    }

    [Fact]
    public void A_script_type_with_the_name_of_a_builtin_type_is_ignored()
    {
        var builtin = SchemaDocument.Parse(File.ReadAllText(s_builtinPath));
        var clashing = SchemaDocument.Parse(ScriptSchemaSample.Json.Replace("\"type\": \"Health\"", "\"type\": \"Transform\""));

        var merged = builtin.MergedWith(clashing);

        Assert.Equal(builtin.Components.Count, merged.Components.Count);
        Assert.Same(builtin.FindComponent("Transform"), merged.FindComponent("Transform"));
    }

    private void WriteHealth(string source)
    {
        _project.Write("Scripts/Health.h", HealthHeader);
        _project.Write("Scripts/Health.cpp", source);
    }

    private ScriptBuildResult Build(Func<IReadOnlyList<string>, ToolResult> runtime)
    {
        var generator = new ScriptSchemaGenerator(RuntimeExe, (exe, arguments) =>
        {
            _runs.Add((exe, arguments));
            return runtime(arguments);
        });
        return new ScriptBuilder(ScriptTestProject.Locator, _project.CreateEngineStub(), generator).Build(_project.Root);
    }

    // Runtime.exe の代わりに、渡されたパスへ見本を書く。
    private static ToolResult WriteSample(IReadOnlyList<string> arguments)
    {
        File.WriteAllText(arguments[^1], ScriptSchemaSample.Json);
        return new ToolResult(0, "");
    }
}
