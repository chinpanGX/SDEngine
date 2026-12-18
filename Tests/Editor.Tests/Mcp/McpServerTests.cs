using System.Diagnostics;
using System.Text;
using System.Text.Json;
using SDEngine.Editor.Mcp;
using SDEngine.Editor.Tests.Cli;
using Xunit;

namespace SDEngine.Editor.Tests.Mcp;

/// <summary>MCP サーバーの土台: <c>initialize</c> の応答と、exe の起動と終了。</summary>
public sealed class McpServerTests
{
    private const string InitializeRequest =
        """{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-06-18","capabilities":{},"clientInfo":{"name":"test","version":"1.0"}}}""";

    [Fact]
    public async Task InitializeReturnsServerNameAndTools()
    {
        await using var host = await McpTestHost.StartAsync();

        Assert.Equal("sdengine", host.Client.ServerInfo?.Name);
        Assert.NotNull(host.Client.ServerCapabilities?.Tools);
    }

    [Fact]
    public async Task ProcessAnswersInitializeAndExitsZeroOnStdinClose()
    {
        using var project = new CliTestHost();
        using var process = StartServer(project.Root);
        var error = process.StandardError.ReadToEndAsync();

        await process.StandardInput.WriteLineAsync(InitializeRequest);
        await process.StandardInput.FlushAsync();
        using var timeout = new CancellationTokenSource(TimeSpan.FromSeconds(30));
        // 応答を受け取ってから閉じる。先に閉じると、応答を書く前にサーバーが終わってよいため。
        var line = await process.StandardOutput.ReadLineAsync(timeout.Token);
        process.StandardInput.Close();
        var rest = await process.StandardOutput.ReadToEndAsync(timeout.Token);
        await process.WaitForExitAsync(timeout.Token);

        Assert.Equal(0, process.ExitCode);
        Assert.False(string.IsNullOrEmpty(line), await error);
        Assert.Equal(string.Empty, rest);
        using var response = JsonDocument.Parse(line);
        Assert.Equal("2.0", response.RootElement.GetProperty("jsonrpc").GetString());
        Assert.Equal(1, response.RootElement.GetProperty("id").GetInt32());
        var result = response.RootElement.GetProperty("result");
        Assert.Equal("sdengine", result.GetProperty("serverInfo").GetProperty("name").GetString());
        Assert.True(result.GetProperty("capabilities").TryGetProperty("tools", out _), await error);
    }

    [Fact]
    public async Task ProcessExitsTwoWithoutAssetsFolder()
    {
        var root = Path.Combine(Path.GetTempPath(), "sdengine-mcp-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(root);
        try
        {
            using var process = StartServer(root);
            process.StandardInput.Close();
            var output = process.StandardOutput.ReadToEndAsync();
            var error = await process.StandardError.ReadToEndAsync();
            using var timeout = new CancellationTokenSource(TimeSpan.FromSeconds(30));
            await process.WaitForExitAsync(timeout.Token);

            Assert.Equal(2, process.ExitCode);
            Assert.False(string.IsNullOrWhiteSpace(error));
            Assert.Equal(string.Empty, await output);
        }
        finally
        {
            Directory.Delete(root, recursive: true);
        }
    }

    private static Process StartServer(string project)
    {
        // テストのプロジェクトが Editor.Mcp を参照するので、exe はテストの出力のフォルダに写される。
        var exe = Path.Combine(AppContext.BaseDirectory, "Editor.Mcp.exe");
        Assert.True(File.Exists(exe), $"Editor.Mcp.exe がありません: {exe}");
        var info = new ProcessStartInfo(exe)
        {
            UseShellExecute = false,
            CreateNoWindow = true,
            RedirectStandardInput = true,
            RedirectStandardOutput = true,
            RedirectStandardError = true,
            StandardOutputEncoding = Encoding.UTF8,
            StandardErrorEncoding = Encoding.UTF8,
            StandardInputEncoding = new UTF8Encoding(false),
        };
        info.ArgumentList.Add("--project");
        info.ArgumentList.Add(project);
        return Process.Start(info)!;
    }
}
