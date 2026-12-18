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
        _ = projectRoot;
        var catalog = CommandCatalog.Load();
        var tools = new McpServerPrimitiveCollection<McpServerTool>();
        foreach (var (name, command) in ToolNaming.Index(catalog.Commands))
        {
            tools.Add(new CliCommandTool(new Tool
            {
                Name = name,
                Description = command.Summary,
                InputSchema = ToolSchema.Create(command, catalog.OutOption),
            }));
        }

        return tools;
    }

    // 入力の形を命令の定義から決めるため、メソッドから型を推す SDK の Create を使わずに派生する。
    private sealed class CliCommandTool(Tool protocolTool) : McpServerTool
    {
        public override Tool ProtocolTool { get; } = protocolTool;

        public override IReadOnlyList<object> Metadata { get; } = [];

        // 実行は Editor.Cli を呼ぶ tools/call を作るときに置き換える。それまでは呼ばれても失敗を返す。
        public override ValueTask<CallToolResult> InvokeAsync(
            RequestContext<CallToolRequestParams> request, CancellationToken cancellationToken = default) =>
            ValueTask.FromResult(new CallToolResult
            {
                IsError = true,
                Content = [new TextContentBlock { Text = $"{ProtocolTool.Name} はまだ実行できません" }],
            });
    }
}
