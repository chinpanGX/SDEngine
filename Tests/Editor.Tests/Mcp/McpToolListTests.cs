using System.Text.Json;
using System.Text.Json.Nodes;
using SDEngine.Editor.Cli;
using Xunit;

namespace SDEngine.Editor.Tests.Mcp;

/// <summary><c>tools/list</c> が <c>help --json</c> の命令と 1 対 1 で並ぶこと。</summary>
public sealed class McpToolListTests
{
    [Fact]
    public async Task ToolNamesMatchHelpJsonCommands()
    {
        await using var host = await McpTestHost.StartAsync();
        var tools = await host.Client.ListToolsAsync();

        var names = tools.Select(t => t.Name).ToList();
        Assert.Equal(names.Count, names.Distinct(StringComparer.Ordinal).Count());
        var expected = HelpCommands().Select(ExpectedName).Order(StringComparer.Ordinal).ToList();
        Assert.Equal(expected, names.Order(StringComparer.Ordinal).ToList());
        Assert.Contains("scene_set_field", names);
        Assert.Contains("prefab_create", names);
        Assert.All(names, n => Assert.Matches("^[A-Za-z0-9_-]+$", n));
    }

    // 使えない文字のある引数の名前は、AI の側でツールごと断られる。
    [Fact]
    public async Task BuildSceneToolsHaveValidPropertyNames()
    {
        await using var host = await McpTestHost.StartAsync();
        var tools = (await host.Client.ListToolsAsync()).Where(t => t.Name.StartsWith("buildscene_", StringComparison.Ordinal)).ToList();

        Assert.Equal(5, tools.Count);
        Assert.All(
            tools.SelectMany(t => t.ProtocolTool.InputSchema.GetProperty("properties").EnumerateObject()),
            property => Assert.Matches("^[a-zA-Z0-9_.-]{1,64}$", property.Name));
    }

    [Fact]
    public async Task InputSchemaMatchesArgumentsAndOptions()
    {
        await using var host = await McpTestHost.StartAsync();
        var tools = (await host.Client.ListToolsAsync()).ToDictionary(t => t.Name, StringComparer.Ordinal);

        foreach (var command in HelpCommands())
        {
            var name = ExpectedName(command);
            var schema = tools[name].ProtocolTool.InputSchema;
            Assert.Equal("object", schema.GetProperty("type").GetString());
            var properties = schema.GetProperty("properties");

            var expectedTypes = new Dictionary<string, string>(StringComparer.Ordinal);
            var expectedRequired = new List<string>();
            foreach (var argument in command["arguments"]!.AsArray())
            {
                var argumentName = argument!["name"]!.GetValue<string>();
                expectedTypes.Add(argumentName, argument["variadic"]!.GetValue<bool>() ? "array" : "string");
                if (argument["required"]!.GetValue<bool>())
                {
                    expectedRequired.Add(argumentName);
                }
            }

            // Add は同じ名前で例外になるので、引数とオプションの名前が重ならないことも確かめる。
            foreach (var option in command["options"]!.AsArray())
            {
                expectedTypes.Add(option!["name"]!.GetValue<string>(), option["value"] is null ? "boolean" : "string");
            }

            expectedTypes.Add("out", "string");

            var actualTypes = properties.EnumerateObject()
                .ToDictionary(p => p.Name, p => p.Value.GetProperty("type").GetString()!, StringComparer.Ordinal);
            Assert.Equal(expectedTypes.OrderBy(p => p.Key, StringComparer.Ordinal), actualTypes.OrderBy(p => p.Key, StringComparer.Ordinal));
            Assert.False(actualTypes.ContainsKey("project"), name);
            foreach (var (propertyName, type) in actualTypes.Where(p => p.Value == "array"))
            {
                Assert.Equal("string", properties.GetProperty(propertyName).GetProperty("items").GetProperty("type").GetString());
            }

            var actualRequired = schema.TryGetProperty("required", out var required)
                ? required.EnumerateArray().Select(r => r.GetString()!).ToList()
                : [];
            Assert.Equal(expectedRequired.Order(StringComparer.Ordinal), actualRequired.Order(StringComparer.Ordinal));
        }
    }

    [Fact]
    public async Task DescriptionIsCommandSummary()
    {
        await using var host = await McpTestHost.StartAsync();
        var tools = (await host.Client.ListToolsAsync()).ToDictionary(t => t.Name, StringComparer.Ordinal);

        foreach (var command in HelpCommands())
        {
            Assert.Equal(command["summary"]!.GetValue<string>(), tools[ExpectedName(command)].Description);
        }
    }

    private static List<JsonNode> HelpCommands()
    {
        using var output = new StringWriter();
        using var error = new StringWriter();
        Assert.Equal(0, CliApp.Run(["help", "--json"], output, error));
        return [.. JsonNode.Parse(output.ToString())!["commands"]!.AsArray().Select(c => c!)];
    }

    private static string ExpectedName(JsonNode command)
    {
        var group = command["group"]?.GetValue<string>() ?? "scene";
        return $"{group}_{command["verb"]!.GetValue<string>().Replace('-', '_')}";
    }
}
