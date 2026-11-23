using System.Diagnostics;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Shell;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Connection;

// FR-EDT-13: ランタイムの起動の引数（N-21-08）、開発用の入口（X-03）、ジョブオブジェクト、ステータスバーへのつなぎ。
public sealed class RuntimeStartupTests
{
    [Fact]
    public void LaunchArguments_ContainEditorEndpointSessionAndEditorPid()
    {
        var request = new RuntimeLaunchRequest(50123, "00112233445566778899aabbccddeeff", 4242, ["--null-render"]);

        var arguments = RuntimeProcessLauncher.BuildArguments(request);

        Assert.Equal(
            ["--editor", "127.0.0.1:50123", "--session", "00112233445566778899aabbccddeeff", "--editor-pid", "4242",
             "--connect-retry", "5", "--null-render"],
            arguments);
    }

    [Fact]
    public void StartupOptions_DefaultsToSpawningNextToTheEditor()
    {
        var options = RuntimeStartupOptions.FromArgs(["--settings-dir", "x"]);

        Assert.True(options.Spawn);
        Assert.Null(options.Port);
        Assert.Empty(options.RuntimeArguments);
        Assert.EndsWith("Runtime.exe", options.RuntimeExePath);
    }

    [Fact]
    public void StartupOptions_ReadDeveloperEntryAndPassThroughArguments()
    {
        var options = RuntimeStartupOptions.FromArgs(
            ["--port", "7000", "--no-spawn", "--runtime-exe", "C:\\r\\Runtime.exe", "--runtime-arg", "--null-render", "--runtime-arg", "--frames"]);

        Assert.Equal(7000, options.Port);
        Assert.False(options.Spawn);
        Assert.Equal("C:\\r\\Runtime.exe", options.RuntimeExePath);
        Assert.Equal(["--null-render", "--frames"], options.RuntimeArguments);
    }

    [Theory]
    [InlineData("--port")]
    [InlineData("--runtime-arg")]
    public void StartupOptions_MissingValue_Throws(string argument)
    {
        Assert.Throws<ArgumentException>(() => RuntimeStartupOptions.FromArgs([argument]));
    }

    [Theory]
    [InlineData("0")]
    [InlineData("65536")]
    [InlineData("abc")]
    [InlineData("-5")]
    public void StartupOptions_BadPort_Throws(string port)
    {
        Assert.Throws<ArgumentException>(() => RuntimeStartupOptions.FromArgs(["--port", port]));
    }

    // 「実装で確かめること」: ジョブオブジェクトの登録の動作。閉じると、入れたプロセスが終わる。
    [Fact]
    public void KillOnCloseJob_EndsTheAssignedProcess_WhenTheJobIsClosed()
    {
        if (!OperatingSystem.IsWindows())
        {
            return;
        }
        var startInfo = new ProcessStartInfo("powershell.exe")
        {
            UseShellExecute = false,
            CreateNoWindow = true,
        };
        startInfo.ArgumentList.Add("-NoProfile");
        startInfo.ArgumentList.Add("-Command");
        startInfo.ArgumentList.Add("Start-Sleep -Seconds 60");
        using var process = Process.Start(startInfo)!;
        try
        {
            var job = KillOnCloseJob.Create();
            job.Assign(process);
            Assert.False(process.HasExited);

            job.Dispose();

            Assert.True(process.WaitForExit(TimeSpan.FromSeconds(10)), "ジョブを閉じたのに、プロセスが終わらない");
        }
        finally
        {
            if (!process.HasExited)
            {
                process.Kill();
            }
        }
    }

    [Fact]
    public void ConnectionStatus_FollowsTheManager_AndPassesTheTextToTheStatusBar()
    {
        var runtime = new FakeRuntime();
        using var manager = new RuntimeConnectionManager(runtime.Launcher, runtime.Endpoint, new TestTimeProvider());
        var statusBar = new StatusBarViewModel();
        var status = new ConnectionStatusViewModel(manager);
        status.ConnectTo(statusBar);
        Assert.Equal("Runtime: Stopped", statusBar.ConnectionText);

        manager.Start();
        Assert.Equal("Runtime: Connecting", statusBar.ConnectionText);
        runtime.SendHello(matchingHashes: true);
        runtime.SendRuntimeReady();
        Assert.Equal("Runtime: Connected", statusBar.ConnectionText);
        Assert.Equal(ConnectionState.Connected, status.State);

        runtime.Endpoint.RaiseDisconnected();
        Assert.Equal("Runtime: Stopped", statusBar.ConnectionText);
        Assert.Equal("Runtime connection lost.", status.StopReason);
    }
}
