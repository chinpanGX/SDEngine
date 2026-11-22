using System.Diagnostics;
using SDEngine.Editor.Core.Connection;
using Xunit;

namespace SDEngine.Editor.UiTests.Connection;

// FR-EDT-13 の受け入れ条件 2（L2。X-04、U-03-6）。実際の Runtime.exe を --null-render で起動する。GPU もデスクトップも要らない。
public sealed class ConnectionIntegrationTests
{
    // 暫定値（案）。測った値を記録し、最後の人の確認で決める（実装で確定すること）。
    private static readonly TimeSpan s_connectedWithin = TimeSpan.FromSeconds(10);

    [Fact]
    public async Task NullRenderRuntime_ReachesConnected_AndRecordsTheTime()
    {
        var states = new List<ConnectionState>();
        using var manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, "--null-render");
        manager.StateChanged += states.Add;
        var stopwatch = Stopwatch.StartNew();

        manager.Start();
        await manager.WaitForStateAsync(ConnectionState.Connected, s_connectedWithin);

        TestLog.Record("FR-EDT-13 Connected までの時間", stopwatch.Elapsed);
        Assert.Equal([ConnectionState.Connecting, ConnectionState.Connected], states);
        Assert.Null(manager.StopReason);
    }

    [Fact]
    public async Task NullRenderRuntime_AnswersTheHandshake_SoARuntimeBuiltForOtherSchemaWouldBeRejected()
    {
        // 同じ Hello の照合を、本物のハッシュで通っていることの裏づけ: 間違ったトークンの相手は Stopped になる。
        var startup = new RuntimeStartupOptions
        {
            RuntimeExePath = RuntimeExe.Path,
            RuntimeArguments = ["--null-render", "--session", "not-the-token"],
        };
        using var manager = RuntimeConnectionManager.Create(startup);

        manager.Start();

        // 後ろの --session が、エディタが渡す --session を上書きする。トークンが合わないので、断られる。
        var exception = await Assert.ThrowsAsync<InvalidOperationException>(
            () => manager.WaitForStateAsync(ConnectionState.Connected, s_connectedWithin));
        Assert.Contains("session mismatch", exception.Message);
        Assert.Equal(ConnectionState.Stopped, manager.State);
    }

    [Fact]
    public async Task Disposing_TheManager_EndsTheRuntimeProcess()
    {
        var manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, "--null-render");
        manager.Start();
        await manager.WaitForStateAsync(ConnectionState.Connected, s_connectedWithin);
        var runtimeProcesses = Process.GetProcessesByName("Runtime")
            .Where(process => IsRuntimeFromBuild(process))
            .ToList();
        Assert.NotEmpty(runtimeProcesses);

        manager.Dispose();

        foreach (var process in runtimeProcesses)
        {
            Assert.True(process.WaitForExit(TimeSpan.FromSeconds(10)), "エディタの管理を閉じたのに、Runtime.exe が残っている");
            process.Dispose();
        }
    }

    private static bool IsRuntimeFromBuild(Process process)
    {
        try
        {
            return string.Equals(process.MainModule?.FileName, RuntimeExe.Path, StringComparison.OrdinalIgnoreCase);
        }
        catch (Exception exception) when (exception is System.ComponentModel.Win32Exception or InvalidOperationException)
        {
            return false;
        }
    }
}
