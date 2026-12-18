using System.Text;
using ModelContextProtocol.Protocol;
using SDEngine.Editor.Cli;
using Xunit;

namespace SDEngine.Editor.Tests.Mcp;

/// <summary>
/// <c>scene_render</c>: 成功なら結果の JSON と PNG の画像を、失敗なら画像なしのエラーを返すこと。
/// Runtime.exe は起こさず、起こすところを差し替える。
/// </summary>
[Collection(RenderLauncherCollection.Name)]
public sealed class McpRenderTests : IDisposable
{
    // PNG の署名から始まる、中身の一致を確かめるためのバイト列（画像として読めなくてよい）。
    private static readonly byte[] s_png = [0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 1, 2, 3, 4, 5];

    private readonly IRuntimeLauncher _launcher = RenderVerbs.Launcher;
    private readonly string _runtimeDirectory = RenderVerbs.RuntimeDirectory;

    public void Dispose()
    {
        RenderVerbs.Launcher = _launcher;
        RenderVerbs.RuntimeDirectory = _runtimeDirectory;
    }

    private static void Prepare(string root, RuntimeRunResult result)
    {
        File.WriteAllText(Path.Combine(root, "main.scene"), "");
        // Runtime.exe のあるフォルダの代わり（中身は見ない。あることだけを確かめる）。
        File.WriteAllText(Path.Combine(root, "Runtime.exe"), "");
        RenderVerbs.RuntimeDirectory = root;
        RenderVerbs.Launcher = new FakeLauncher(result);
    }

    private static Task<CallToolResult> RenderAsync(McpTestHost host) =>
        host.Client.CallToolAsync("scene_render", new Dictionary<string, object?>
        {
            ["scene"] = "main.scene",
            ["out"] = "shot.png",
        }).AsTask();

    [Fact]
    public async Task RenderReturnsTextAndPngImage()
    {
        await using var host = await McpTestHost.StartAsync();
        Prepare(host.Root, new RuntimeRunResult(0, ""));

        var result = await RenderAsync(host);

        Assert.NotEqual(true, result.IsError);
        Assert.Equal(2, result.Content.Count);
        var text = Assert.IsType<TextContentBlock>(result.Content[0]);
        Assert.Contains("shot.png", text.Text);
        var image = Assert.IsType<ImageContentBlock>(result.Content[1]);
        Assert.Equal("image/png", image.MimeType);
        var decoded = Convert.FromBase64String(Encoding.UTF8.GetString(image.Data.Span));
        Assert.Equal(File.ReadAllBytes(Path.Combine(host.Root, "shot.png")), decoded);
        Assert.Equal(s_png, decoded);
    }

    [Fact]
    public async Task RenderFailureReturnsNoImage()
    {
        await using var host = await McpTestHost.StartAsync();
        Prepare(host.Root, new RuntimeRunResult(3, "device lost"));

        var result = await RenderAsync(host);

        Assert.True(result.IsError);
        Assert.DoesNotContain(result.Content, block => block is ImageContentBlock);
    }

    /// <summary>Runtime.exe の代わり。<c>--capture</c> の先に決まったバイト列を書き、決まった結果を返す。</summary>
    private sealed class FakeLauncher(RuntimeRunResult result) : IRuntimeLauncher
    {
        public RuntimeRunResult Run(
            string executable, IReadOnlyList<string> arguments, string workingDirectory, TimeSpan timeout)
        {
            File.WriteAllBytes(arguments[arguments.Count - 1], s_png);
            return result;
        }
    }
}
