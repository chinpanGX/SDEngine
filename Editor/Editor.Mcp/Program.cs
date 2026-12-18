using System.Text;
using ModelContextProtocol.Server;
using SDEngine.Editor.Mcp;

// 標準出力は MCP の通信だけに使うので、UTF-8（BOM なし）にしておく。
Console.OutputEncoding = new UTF8Encoding(false);

var project = McpServerFactory.ResolveProject(args, Console.Error);
if (project is null)
{
    return 2;
}

// ロガーを渡さないので、SDK のログは標準出力に出ない。
await using var transport = new StdioServerTransport(McpServerFactory.ServerName);
await using var server = McpServer.Create(transport, McpServerFactory.CreateOptions(project));
await server.RunAsync();
return 0;
