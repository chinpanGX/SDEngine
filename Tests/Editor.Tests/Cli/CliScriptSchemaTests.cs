using System.Text.Json.Nodes;
using SDEngine.Editor.Cli;
using SDEngine.Editor.Tests.Scripts;
using Xunit;

namespace SDEngine.Editor.Tests.Cli;

// schema が、プロジェクトのスクリプトの型も返す。
public sealed class CliScriptSchemaTests : IDisposable
{
    private readonly DirectoryInfo _project = Directory.CreateTempSubdirectory("sd-cli-script-schema");

    public void Dispose()
    {
        _project.Delete(true);
    }

    private (int ExitCode, string Output, string Error) Run(params string[] args)
    {
        using var output = new StringWriter();
        using var error = new StringWriter();
        var code = CliApp.Run([.. args, "--project", _project.FullName], output, error);
        return (code, output.ToString(), error.ToString());
    }

    [Fact]
    public void Schema_lists_the_script_types_of_the_project_with_the_builtin_types()
    {
        ScriptSchemaSample.WriteTo(_project.FullName);

        var result = Run("schema");

        Assert.True(result.ExitCode == 0, result.Error);
        var components = JsonNode.Parse(result.Output)!["components"]!.AsArray();
        Assert.Contains(components, component => component!["type"]!.GetValue<string>() == "Transform");
        var health = Assert.Single(components, component => component!["type"]!.GetValue<string>() == ScriptSchemaSample.TypeName);
        Assert.Equal(ScriptSchemaSample.FieldNames, health!["fields"]!.AsArray().Select(field => field!["name"]!.GetValue<string>()));
    }

    [Fact]
    public void Schema_without_a_project_schema_lists_no_script_type()
    {
        var result = Run("schema");

        Assert.True(result.ExitCode == 0, result.Error);
        var components = JsonNode.Parse(result.Output)!["components"]!.AsArray();
        Assert.DoesNotContain(components, component => component!["type"]!.GetValue<string>() == ScriptSchemaSample.TypeName);
    }

    [Fact]
    public void A_broken_project_schema_is_a_failure_that_names_the_file()
    {
        ScriptSchemaSample.WriteTo(_project.FullName);
        File.WriteAllText(Path.Combine(_project.FullName, "Library", "ScriptAssemblies", "schema.json"), "{");

        var result = Run("schema");

        Assert.NotEqual(0, result.ExitCode);
        Assert.Contains("ScriptAssemblies", result.Error);
    }
}
