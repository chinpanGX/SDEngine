using System.Text.Json.Nodes;
using SDEngine.Editor.Cli;

namespace SDEngine.Editor.Mcp;

/// <summary>
/// 命令の引数。<c>help --json</c> の <c>arguments</c> の 1 つ。<see cref="Name"/> はツールの入力の項目の名前。
/// <see cref="CliName"/> は CLI の使い方での書き方で、<see cref="Name"/> と違うときだけ入る。
/// </summary>
public sealed record CliCommandArgument(string Name, bool Required, bool Variadic, string? CliName = null);

/// <summary>命令のオプション。<see cref="Value"/> が null なら値を取らない。</summary>
public sealed record CliCommandOption(string Name, string? Value, string Summary);

/// <summary>Editor.Cli の命令 1 つ。<see cref="Group"/> が null ならシーンの操作。</summary>
public sealed record CliCommand(
    string? Group,
    string Verb,
    string Summary,
    IReadOnlyList<CliCommandArgument> Arguments,
    IReadOnlyList<CliCommandOption> Options);

/// <summary>
/// Editor.Cli の命令の一覧。命令の表を公開せず <c>help --json</c> から読むのは、
/// CLI の使い方と MCP のツールが同じ定義から作られることを保つため。
/// </summary>
public sealed class CommandCatalog
{
    private CommandCatalog(IReadOnlyList<CliCommand> commands, CliCommandOption outOption)
    {
        Commands = commands;
        OutOption = outOption;
    }

    /// <summary>すべての命令。</summary>
    public IReadOnlyList<CliCommand> Commands { get; }

    /// <summary>共通のオプション <c>--out</c>。すべてのツールに足す。</summary>
    public CliCommandOption OutOption { get; }

    /// <summary><c>CliApp.Run(["help", "--json"])</c> をプロセスの中で呼んで一覧を読む。</summary>
    public static CommandCatalog Load()
    {
        using var output = new StringWriter();
        using var error = new StringWriter();
        if (CliApp.Run(["help", "--json"], output, error) != 0)
        {
            throw new InvalidOperationException($"Editor.Cli の help --json が失敗しました: {error}");
        }

        var help = JsonNode.Parse(output.ToString())!;
        var commands = help["commands"]!.AsArray().Select(c => new CliCommand(
            c!["group"]?.GetValue<string>(),
            c["verb"]!.GetValue<string>(),
            c["summary"]!.GetValue<string>(),
            [.. c["arguments"]!.AsArray().Select(ReadArgument)],
            [.. c["options"]!.AsArray().Select(ReadOption)])).ToList();
        var outOption = help["globalOptions"]!.AsArray().Select(ReadOption).Single(o => o.Name == "out");
        return new CommandCatalog(commands, outOption);
    }

    private static CliCommandArgument ReadArgument(JsonNode? argument)
    {
        var cliName = argument!["name"]!.GetValue<string>();
        var name = ToolNaming.PropertyName(cliName);
        return new(
            name, argument["required"]!.GetValue<bool>(), argument["variadic"]!.GetValue<bool>(),
            name == cliName ? null : cliName);
    }

    private static CliCommandOption ReadOption(JsonNode? option) => new(
        option!["name"]!.GetValue<string>(), option["value"]?.GetValue<string>(), option["summary"]!.GetValue<string>());
}
