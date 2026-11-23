using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Shell;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Sync;

// 受け入れ条件 1: C# の受信（FR-EDT-03）
public sealed class StatsHandlerTests
{
    [Fact]
    public void StatsSample_IsShownInTheStatusBar()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        using var router = new RuntimeEventRouter(channel);
        var status = new StatusBarViewModel();
        new StatsHandler(status).Attach(router);

        channel.RaiseMessage(Envelope.Parse(RepoFile.ReadTestData(Path.Combine("messages", "Stats.json"))));

        Assert.Equal("CPU 2.50 ms", status.CpuText);
        // 見本の gpuMs は -1（測っていない）。
        Assert.Equal("GPU - ms", status.GpuText);
        Assert.Equal("Debug Layer ON (2 errors)", status.DebugLayerText);
    }

    [Fact]
    public void AMeasuredGpuTime_IsShownWithTwoDecimals()
    {
        var status = new StatusBarViewModel();

        new StatsHandler(status).Handle(new Stats { CpuMs = 1.5f, GpuMs = 3.25f, DebugLayerEnabled = true });

        Assert.Equal("GPU 3.25 ms", status.GpuText);
        Assert.Equal("Debug Layer ON", status.DebugLayerText);
    }
}
