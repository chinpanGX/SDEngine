using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Sync;

// FR-PRJ-03、D-EDT-23: ランタイムの AssetReloaded を受け、受けた時刻を記録する。見本は C++ の RuntimeEventTests と同じファイル（D-TST-09）。
public sealed class AssetReloadedHandlerTests : IDisposable
{
    private readonly FakeRuntimeChannel _channel = new(connected: true);
    private readonly RuntimeEventRouter _router;

    public AssetReloadedHandlerTests()
    {
        _router = new RuntimeEventRouter(_channel);
    }

    public void Dispose()
    {
        _router.Dispose();
    }

    [Fact]
    public void TheSample_IsRecordedWithTheTimeItArrived()
    {
        var time = new TestTimeProvider();
        var handler = new AssetReloadedHandler(time);
        handler.Attach(_router);
        var seen = new List<AssetReload>();
        handler.Reloaded += seen.Add;

        _channel.RaiseMessage(Envelope.Parse(RepoFile.ReadTestData(Path.Combine("messages", "AssetReloaded.json"))));

        var reload = Assert.Single(handler.Reloads);
        Assert.Equal("0123456789abcdef0123456789abcdef", reload.Guid);
        Assert.Equal("Texture", reload.Kind);
        Assert.Equal(time.GetUtcNow(), reload.ReceivedAt);
        Assert.Equal([reload], seen);
        Assert.Equal(0, _router.UnhandledCount);
    }
}
