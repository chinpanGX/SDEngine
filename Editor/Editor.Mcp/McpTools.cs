using ModelContextProtocol.Protocol;
using ModelContextProtocol.Server;

namespace SDEngine.Editor.Mcp;

/// <summary>サーバーに見せるツールの登録の入口。</summary>
public static class McpTools
{
    /// <summary>
    /// Editor.Cli の命令ごとに 1 つのツールを作る。一覧が空でも null にしないのは、
    /// <c>initialize</c> でツールの機能を知らせるため（一覧が null だと、SDK はツールの機能を返さない）。
    /// </summary>
    public static McpServerPrimitiveCollection<McpServerTool> Create(string projectRoot)
    {
        var catalog = CommandCatalog.Load();
        var invoker = new CliInvoker(projectRoot);
        var tools = new McpServerPrimitiveCollection<McpServerTool>();
        foreach (var (name, command) in ToolNaming.Index(catalog.Commands))
        {
            var protocolTool = new Tool
            {
                Name = name,
                Description = command.Summary,
                InputSchema = ToolSchema.Create(command, catalog.OutOption),
            };
            tools.Add(new CliCommandTool(protocolTool, command, catalog.OutOption, invoker));
        }

        return tools;
    }

    // 入力の形を命令の定義から決めるため、メソッドから型を推す SDK の Create を使わずに派生する。
    private sealed class CliCommandTool(
        Tool protocolTool, CliCommand command, CliCommandOption outOption, CliInvoker invoker) : McpServerTool
    {
        public override Tool ProtocolTool { get; } = protocolTool;

        public override IReadOnlyList<object> Metadata { get; } = [];

        // 成功は標準出力の JSON を、失敗（操作の失敗、使い方の誤り）は標準エラーの文字を、そのまま返す。
        public override async ValueTask<CallToolResult> InvokeAsync(
            RequestContext<CallToolRequestParams> request, CancellationToken cancellationToken = default)
        {
            var args = invoker.BuildArguments(command, outOption, request.Params?.Arguments, out var error);
            if (args is null)
            {
                return Result(error, isError: true);
            }

            var invocation = await invoker.RunAsync(args, cancellationToken).ConfigureAwait(false);
            return invocation.ExitCode == 0
                ? Result(invocation.Output, isError: false)
                : Result(invocation.Error, isError: true);
        }

        private static CallToolResult Result(string text, bool isError) => new()
        {
            IsError = isError,
            Content = [new TextContentBlock { Text = text }],
        };
    }
}
