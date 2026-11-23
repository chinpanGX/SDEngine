using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Shell;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Shell;

// 受け入れ条件 1（FR-EDT-05）
public sealed class StatusBarViewModelTests
{
    [Fact]
    public void StatusBarShowsConnectionLatestLogTimesAndDebugLayer()
    {
        var status = new StatusBarViewModel();
        status.SetConnectionText("Runtime: Connected");
        status.SetLatestLog("Info", "Lit.hlsl compiled");
        status.SetStats(cpuMs: 1.2, gpuMs: 3.1, debugLayerEnabled: true, debugLayerErrorCount: 3);
        Assert.Equal("Runtime: Connected", status.ConnectionText);
        Assert.Equal("Lit.hlsl compiled", status.LatestLog);
        Assert.Equal("Info", status.LatestLogLevel);
        Assert.Equal("CPU 1.20 ms", status.CpuText);
        Assert.Equal("GPU 3.10 ms", status.GpuText);
        Assert.Equal("Debug Layer ON (3 errors)", status.DebugLayerText);
    }

    [Fact]
    public void DefaultsShowStoppedAndDebugLayerOff()
    {
        var status = new StatusBarViewModel();
        Assert.Equal("Runtime: Stopped", status.ConnectionText);
        Assert.Equal("Debug Layer OFF", status.DebugLayerText);
    }

    [Theory]
    [InlineData(true, 0, "Debug Layer ON")]
    [InlineData(false, 0, "Debug Layer OFF")]
    [InlineData(false, 2, "Debug Layer OFF")]
    public void DebugLayerTextFollowsStateAndErrorCount(bool enabled, int errors, string expected)
    {
        var status = new StatusBarViewModel();
        status.SetStats(0, 0, enabled, errors);
        Assert.Equal(expected, status.DebugLayerText);
    }

    // FR-EDT-13 の受け入れ条件 1: 本物の接続状態（RuntimeConnectionManager）が、中央の文字につながる。
    [Fact]
    public void ConnectionTextFollowsTheRealConnectionState()
    {
        var runtime = new FakeRuntime();
        using var manager = new RuntimeConnectionManager(runtime.Launcher, runtime.Endpoint, new TestTimeProvider());
        var status = new StatusBarViewModel();
        new ConnectionStatusViewModel(manager).ConnectTo(status);

        manager.Start();
        Assert.Equal("Runtime: Connecting", status.ConnectionText);
        runtime.SendHello(matchingHashes: true);
        runtime.SendRuntimeReady();
        Assert.Equal("Runtime: Connected", status.ConnectionText);
    }
}
