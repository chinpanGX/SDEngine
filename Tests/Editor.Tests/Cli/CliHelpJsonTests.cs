using System.Text.Json;
using System.Text.Json.Nodes;
using Xunit;

namespace SDEngine.Editor.Tests.Cli;

// help --json（機械で読める使い方）。
[Collection(RenderLauncherCollection.Name)]
public sealed class CliHelpJsonTests
{
    private static JsonObject HelpJson(CliTestHost host)
    {
        var result = host.Run("help", "--json");
        Assert.Equal(0, result.ExitCode);
        return JsonNode.Parse(result.Output)!.AsObject();
    }

    private static List<(string? Group, string Verb, JsonObject Command)> Commands(JsonObject help) =>
        [.. help["commands"]!.AsArray().Select(c => c!.AsObject())
            .Select(c => ((string?)c["group"], (string)c["verb"]!, c))];

    [Fact]
    public void AssetCreateListsScriptKinds()
    {
        using var host = new CliTestHost();
        var command = Commands(HelpJson(host)).Single(c => c.Group == "asset" && c.Verb == "create").Command;

        Assert.Equal("scene|volume|material|component|system", (string)command["arguments"]![0]!["name"]!);
        Assert.Contains("component and system require --name", (string)command["summary"]!);
    }

    [Fact]
    public void CommandsMatchAcceptedVerbs()
    {
        using var host = new CliTestHost();
        var commands = Commands(HelpJson(host));
        var pairs = commands.Select(c => (c.Group, c.Verb)).ToList();
        Assert.Equal(pairs.Count, pairs.Distinct().Count());

        // 足りないものが無いこと: 文の help に出る操作が、すべて commands にある。
        var usageLines = host.Run("help").Output.Split('\n')
            .Where(l => l.StartsWith("  ", StringComparison.Ordinal) && !l.StartsWith("   ", StringComparison.Ordinal)
                && !l.StartsWith("  --", StringComparison.Ordinal) && l.Trim() != "help")
            .Select(l => l.Trim().Split(' ')).ToList();
        Assert.NotEmpty(usageLines);
        foreach (var words in usageLines)
        {
            Assert.True(pairs.Contains((null, words[0])) || (words.Length > 1 && pairs.Contains((words[0], words[1]))),
                $"commands に無い: {string.Join(' ', words)}");
        }

        // 余るものが無いこと: commands のどの組も、知らない動詞として断られない。
        foreach (var (group, verb, _) in commands)
        {
            var result = group is null ? host.Run(verb) : host.Run(group, verb);
            Assert.DoesNotContain("知らない動詞", result.Error);
        }
        Assert.DoesNotContain(("prefab", "frobnicate"), pairs);
        Assert.DoesNotContain((null, "frobnicate"), pairs);
        Assert.DoesNotContain((null, "help"), pairs);
    }

    [Fact]
    public void MissingRequiredArgumentReturnsTwo()
    {
        using var host = new CliTestHost();
        var checkedCount = 0;
        foreach (var (group, verb, command) in Commands(HelpJson(host)))
        {
            var required = command["arguments"]!.AsArray().Count(a => (bool)a!["required"]!);
            if (required == 0)
            {
                continue;
            }
            var args = new List<string>();
            if (group is not null)
            {
                args.Add(group);
            }
            args.Add(verb);
            args.AddRange(Enumerable.Repeat("x", required - 1));
            var result = host.Run([.. args]);
            Assert.True(result.ExitCode == 2, $"{group} {verb}: 終了コード {result.ExitCode}");
            Assert.Equal("", result.Output);
            checkedCount++;
        }
        Assert.True(checkedCount > 0);
    }

    [Fact]
    public void OutputIsJsonAndExitZero()
    {
        using var host = new CliTestHost();
        var result = host.Run("help", "--json");
        Assert.Equal(0, result.ExitCode);
        Assert.Equal("", result.Error);
        using var document = JsonDocument.Parse(result.Output);
        var help = JsonNode.Parse(result.Output)!.AsObject();

        var commands = help["commands"]!.AsArray();
        Assert.NotEmpty(commands);
        foreach (var command in commands.Select(c => c!.AsObject()))
        {
            Assert.False(string.IsNullOrWhiteSpace((string?)command["summary"]), (string?)command["verb"]);
            Assert.DoesNotContain('\n', (string)command["summary"]!);
            foreach (var argument in command["arguments"]!.AsArray())
            {
                Assert.False(string.IsNullOrEmpty((string?)argument!["name"]));
                _ = (bool)argument["required"]!;
                _ = (bool)argument["variadic"]!;
            }
            foreach (var option in command["options"]!.AsArray())
            {
                Assert.False(string.IsNullOrEmpty((string?)option!["name"]));
                Assert.True(option.AsObject().ContainsKey("value"));
                Assert.False(string.IsNullOrWhiteSpace((string?)option["summary"]));
            }
        }
        var globals = help["globalOptions"]!.AsArray().Select(o => (string)o!["name"]!).ToList();
        Assert.Contains("project", globals);
        Assert.Contains("out", globals);
        var exitCodes = help["exitCodes"]!.AsObject();
        Assert.Equal(["0", "1", "2"], exitCodes.Select(e => e.Key).Order());
    }
}
