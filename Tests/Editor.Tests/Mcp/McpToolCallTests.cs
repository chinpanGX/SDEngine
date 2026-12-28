using ModelContextProtocol.Protocol;
using SDEngine.Editor.Mcp;
using SDEngine.Editor.Tests.Cli;
using Xunit;

namespace SDEngine.Editor.Tests.Mcp;

/// <summary><c>tools/call</c> が、同じ引数の Editor.Cli と同じ結果になること。</summary>
public sealed class McpToolCallTests
{
    private static string Source => Path.Combine(RepoFile.Root, "Tests", "Scenes", "ecs06_three_levels.scene");

    private const string ChildId = "11111111111111112222222222222222";
    private const string GrandchildId = "aaaaaaaaaaaaaaaabbbbbbbbbbbbbbbb";
    private const string MissingId = "ffffffffffffffffffffffffffffffff";

    // 元のシーンをプロジェクトに写す。ツールにはプロジェクトからの相対パスを渡す
    // （期待を作るプロジェクトとフォルダが違っても、同じ引数になるため）。
    private static string CopySource(string root)
    {
        var path = Path.Combine(root, "a.scene");
        File.Copy(Source, path);
        return path;
    }

    private static string Text(CallToolResult result) =>
        Assert.IsType<TextContentBlock>(Assert.Single(result.Content)).Text;

    private static string Normalized(string path) => CliTestHost.NormalizeIds(File.ReadAllText(path));

    [Fact]
    public async Task SceneCreateWritesSameBytesAsCli()
    {
        await using var host = await McpTestHost.StartAsync();
        var path = CopySource(host.Root);
        using var cli = new CliTestHost();
        var expectedPath = CopySource(cli.Root);
        var expected = cli.Run("create", "a.scene", "Cube", "--parent", ChildId, "--name", "箱", "--position", "[1.5,-2,3]");
        Assert.Equal(0, expected.ExitCode);

        var result = await host.Client.CallToolAsync("scene_create", new Dictionary<string, object?>
        {
            ["scene"] = "a.scene",
            ["template"] = "Cube",
            ["parent"] = ChildId,
            ["name"] = "箱",
            ["position"] = "[1.5,-2,3]",
        });

        Assert.NotEqual(true, result.IsError);
        Assert.Equal(CliTestHost.NormalizeIds(expected.Output), CliTestHost.NormalizeIds(Text(result)));
        Assert.Equal(Normalized(expectedPath), Normalized(path));
    }

    [Fact]
    public async Task RenamedSceneArgumentsReachCli()
    {
        await using var host = await McpTestHost.StartAsync();
        var path = CopySource(host.Root);
        using var cli = new CliTestHost();
        var expectedPath = CopySource(cli.Root);
        var reparented = cli.Run("reparent", "a.scene", GrandchildId, "root", "--index", "0");
        var edited = cli.Run("set-field", "a.scene", ChildId, "Transform.localEulerAngles", "[10,90,0]");
        Assert.Equal(0, reparented.ExitCode);
        Assert.Equal(0, edited.ExitCode);

        var reparentResult = await host.Client.CallToolAsync("scene_reparent", new Dictionary<string, object?>
        {
            ["scene"] = "a.scene",
            ["id"] = GrandchildId,
            ["parent"] = "root",
            ["index"] = "0",
        });
        var editResult = await host.Client.CallToolAsync("scene_set_field", new Dictionary<string, object?>
        {
            ["scene"] = "a.scene",
            ["id"] = ChildId,
            ["field"] = "Transform.localEulerAngles",
            ["json"] = "[10,90,0]",
        });

        Assert.NotEqual(true, reparentResult.IsError);
        Assert.NotEqual(true, editResult.IsError);
        Assert.Equal(reparented.Output, Text(reparentResult));
        Assert.Equal(edited.Output, Text(editResult));
        Assert.Equal(Normalized(expectedPath), Normalized(path));
    }

    [Fact]
    public async Task RenamedAssetAndVolumeArgumentsReachCli()
    {
        const string Profile = "Assets/P.volumeprofile";
        await using var host = await McpTestHost.StartAsync();
        using var cli = new CliTestHost();
        string[][] steps =
        [
            ["asset", "create", "volume", "Assets", "--name", "P"],
            ["volume", "add", Profile, "Bloom"],
            ["volume", "override", Profile, "Bloom.intensity", "true"],
            ["volume", "active", Profile, "Bloom", "false"],
        ];
        var expected = steps.Select(step => cli.Run(step)).ToList();
        Assert.All(expected, e => Assert.Equal(0, e.ExitCode));

        var results = new[]
        {
            await host.Client.CallToolAsync("asset_create", new Dictionary<string, object?>
            {
                ["kind"] = "volume", ["folder"] = "Assets", ["name"] = "P",
            }),
            await host.Client.CallToolAsync("volume_add", new Dictionary<string, object?>
            {
                ["profile"] = Profile, ["type"] = "Bloom",
            }),
            await host.Client.CallToolAsync("volume_override", new Dictionary<string, object?>
            {
                ["profile"] = Profile, ["type.parameter"] = "Bloom.intensity", ["value"] = "true",
            }),
            await host.Client.CallToolAsync("volume_active", new Dictionary<string, object?>
            {
                ["profile"] = Profile, ["type"] = "Bloom", ["value"] = "false",
            }),
        };

        Assert.All(results, r => Assert.NotEqual(true, r.IsError));
        // 作成の結果は GUID が毎回変わるので、番号に置き換えて比べる。
        Assert.Equal(
            expected.Select(e => CliTestHost.NormalizeIds(e.Output)), results.Select(r => CliTestHost.NormalizeIds(Text(r))));
        Assert.Equal(File.ReadAllText(cli.PathOf(Profile)), File.ReadAllText(Path.Combine(host.Root, Profile)));
    }

    [Fact]
    public async Task FailureReturnsIsErrorAndKeepsFile()
    {
        await using var host = await McpTestHost.StartAsync();
        var path = CopySource(host.Root);
        var before = CliTestHost.Hash(path);
        using var cli = new CliTestHost();
        CopySource(cli.Root);
        var expected = cli.Run("delete", "a.scene", MissingId);
        Assert.Equal(1, expected.ExitCode);

        var result = await host.Client.CallToolAsync("scene_delete", new Dictionary<string, object?>
        {
            ["scene"] = "a.scene",
            ["id"] = new[] { MissingId },
        });

        Assert.True(result.IsError);
        Assert.Equal(expected.Error, Text(result));
        Assert.Equal(before, CliTestHost.Hash(path));
    }

    [Fact]
    public async Task MissingRequiredArgumentReturnsIsError()
    {
        await using var host = await McpTestHost.StartAsync();
        var path = CopySource(host.Root);
        var before = CliTestHost.Hash(path);

        var result = await host.Client.CallToolAsync("scene_delete", new Dictionary<string, object?>
        {
            ["scene"] = "a.scene",
        });

        Assert.True(result.IsError);
        Assert.Contains("id", Text(result), StringComparison.Ordinal);
        Assert.Equal(before, CliTestHost.Hash(path));
    }

    [Fact]
    public async Task ConcurrentCallsRunOneByOne()
    {
        await using var host = await McpTestHost.StartAsync();
        var path = CopySource(host.Root);
        using var cli = new CliTestHost();
        var expectedPath = CopySource(cli.Root);
        var expected = cli.Run("create", "a.scene", "Cube");
        Assert.Equal(0, cli.Run("create", "a.scene", "Cube").ExitCode);

        // 同じ引数を 2 つ送るので、どちらが先に実行されても、1 つずつ送ったときと同じファイルになる。
        // 重なって実行されると、片方の書き込みが失われる。
        var arguments = new Dictionary<string, object?> { ["scene"] = "a.scene", ["template"] = "Cube" };
        var results = await Task.WhenAll(
            host.Client.CallToolAsync("scene_create", arguments).AsTask(),
            host.Client.CallToolAsync("scene_create", arguments).AsTask());

        Assert.All(results, result =>
        {
            Assert.NotEqual(true, result.IsError);
            Assert.Equal(CliTestHost.NormalizeIds(expected.Output), CliTestHost.NormalizeIds(Text(result)));
        });
        Assert.Equal(Normalized(expectedPath), Normalized(path));
    }

    [Fact]
    public async Task InvokerRunsOneAtATime()
    {
        var running = 0;
        var overlapped = false;
        var invoker = new CliInvoker("unused", (_, _, _) =>
        {
            overlapped |= Interlocked.Increment(ref running) > 1;
            Thread.SpinWait(200_000);
            Interlocked.Decrement(ref running);
            return 0;
        });

        await Task.WhenAll(Enumerable.Range(0, 8).Select(_ => invoker.RunAsync([])));

        Assert.False(overlapped);
    }

    [Fact]
    public async Task ConsoleOutGoesToStandardError()
    {
        var marker = "console-out-" + Guid.NewGuid().ToString("N");
        var invoker = new CliInvoker("unused", (_, output, _) =>
        {
            System.Console.Out.Write(marker);
            output.Write("{}");
            return 0;
        });
        var consoleOut = System.Console.Out;
        var consoleError = System.Console.Error;
        using var capturedError = new StringWriter();
        System.Console.SetError(capturedError);
        try
        {
            var result = await invoker.RunAsync([]);

            // ツールの結果（通信に載る文字）には混ざらず、標準エラーに出る。
            Assert.Equal("{}", result.Output);
            Assert.Contains(marker, capturedError.ToString(), StringComparison.Ordinal);
            Assert.Same(consoleOut, System.Console.Out);
        }
        finally
        {
            System.Console.SetError(consoleError);
        }
    }
}
