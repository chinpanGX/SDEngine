using System.IO.Pipelines;
using ModelContextProtocol.Client;
using ModelContextProtocol.Protocol;
using ModelContextProtocol.Server;
using SDEngine.Editor.Mcp;
using SDEngine.Editor.Tests.Cli;

namespace SDEngine.Editor.Tests.Mcp;

/// <summary>
/// MCP のテストの土台。一時のプロジェクトを作り、exe と同じ設定のサーバーとクライアントを
/// プロセスの中のパイプでつなぐ（プロセスを起動せずに速く確かめるため）。
/// </summary>
public sealed class McpTestHost : IAsyncDisposable
{
    private readonly CliTestHost _project = new();
    private readonly Pipe _toServer = new();
    private readonly Pipe _toClient = new();
    private readonly CancellationTokenSource _stop = new();
    private McpServer? _server;
    private Task? _serverRun;

    /// <summary>一時のプロジェクトのフォルダ。</summary>
    public string Root => _project.Root;

    /// <summary>つないだクライアント。<see cref="StartAsync"/> のあとに使える。</summary>
    public McpClient Client { get; private set; } = null!;

    public static async Task<McpTestHost> StartAsync()
    {
        var host = new McpTestHost();
        var transport = new StreamServerTransport(
            host._toServer.Reader.AsStream(), host._toClient.Writer.AsStream(), McpServerFactory.ServerName);
        host._server = McpServer.Create(transport, McpServerFactory.CreateOptions(host.Root));
        host._serverRun = host._server.RunAsync(host._stop.Token);
        host.Client = await McpClient.CreateAsync(
            new StreamClientTransport(host._toServer.Writer.AsStream(), host._toClient.Reader.AsStream()));
        return host;
    }

    public async ValueTask DisposeAsync()
    {
        await Client.DisposeAsync();
        await _stop.CancelAsync();
        if (_serverRun is not null)
        {
            try
            {
                await _serverRun;
            }
            catch (OperationCanceledException)
            {
            }
        }

        if (_server is not null)
        {
            await _server.DisposeAsync();
        }

        _stop.Dispose();
        _project.Dispose();
    }
}
