using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Sync;

// 受け入れ条件 1: C# の受信（FR-EDT-03）。見本は C++ の RuntimeEventTests と同じファイル（Tests/Data/Protocol/messages/。D-TST-09）。
public sealed class RuntimeEventRouterTests : IDisposable
{
    private readonly FakeRuntimeChannel _channel = new(connected: true);
    private readonly RuntimeEventRouter _router;

    public RuntimeEventRouterTests()
    {
        _router = new RuntimeEventRouter(_channel);
    }

    public void Dispose()
    {
        _router.Dispose();
    }

    private static Envelope Sample(string name)
    {
        return Envelope.Parse(RepoFile.ReadTestData(Path.Combine("messages", name + ".json")));
    }

    [Fact]
    public void LogBatchSample_IsDeliveredToTheLogReceiver()
    {
        LogBatch? received = null;
        _router.Register<LogBatch>(message => received = message);

        _channel.RaiseMessage(Sample("LogBatch"));

        Assert.NotNull(received);
        Assert.Equal(2, received.Entries.Count);
        Assert.Equal("Warning", received.Entries[0].Level);
        Assert.Equal("Shader", received.Entries[0].Category);
        Assert.Equal(1763900000000, received.Entries[0].Time);
        Assert.Equal(12, received.Entries[0].Line);
        Assert.Equal("起動した", received.Entries[1].Message);
        Assert.Equal(0, _router.UnhandledCount);
    }

    [Fact]
    public void GizmoSamples_AreDeliveredToTheirOwnReceivers()
    {
        GizmoBegin? begin = null;
        GizmoUpdate? update = null;
        _router.Register<GizmoBegin>(message => begin = message);
        _router.Register<GizmoUpdate>(message => update = message);

        _channel.RaiseMessage(Sample("GizmoBegin"));
        _channel.RaiseMessage(Sample("GizmoUpdate"));

        Assert.Equal(3, begin!.Session);
        Assert.Equal(GizmoTool.Move, begin.Tool);
        Assert.Equal(GizmoSpace.Local, begin.Space);
        Assert.Equal("000000000000000000000000000000b2", Assert.Single(begin.Entities).Guid);
        Assert.Equal(3, update!.Session);
    }

    [Fact]
    public void AResponse_IsDeliveredWithItsCorrelationNumber()
    {
        PickAtResult? result = null;
        long? corr = null;
        _router.Register<PickAtResult>((message, envelope) =>
        {
            result = message;
            corr = envelope.Corr;
        });

        _channel.RaiseMessage(Sample("PickAtResult"));

        Assert.True(result!.Hit);
        Assert.Equal(77, corr);
    }

    [Fact]
    public void UnknownEventType_IsCountedAndIgnored()
    {
        _router.Register<LogBatch>(_ => Assert.Fail("呼ばれない"));

        _channel.RaiseMessage(Envelope.Parse("""{"kind":"evt","type":"FutureEvent","body":{"x":1}}"""));
        _channel.RaiseMessage(Sample("Stats"));

        Assert.Equal(2, _router.UnhandledCount);
    }

    [Fact]
    public void ABodyWithAWrongValueType_IsCountedAndNotDelivered()
    {
        var called = false;
        _router.Register<Stats>(_ => called = true);

        _channel.RaiseMessage(Envelope.Parse("""{"kind":"evt","type":"Stats","body":{"fps":"fast"}}"""));

        Assert.False(called);
        Assert.Equal(1, _router.MalformedCount);
    }

    [Fact]
    public void ACommandFromTheRuntime_IsNotRoutedToAnEventReceiver()
    {
        var called = false;
        _router.Register<SetSelection>(_ => called = true);

        _channel.RaiseMessage(Sample("SetSelection"));

        Assert.False(called);
        Assert.Equal(1, _router.UnhandledCount);
    }

    [Fact]
    public void RegisteringTwoReceiversForOneType_Throws()
    {
        _router.Register<Stats>(_ => { });

        Assert.Throws<InvalidOperationException>(() => _router.Register<Stats>(_ => { }));
    }

    [Fact]
    public void AfterDispose_NothingIsDelivered()
    {
        var called = false;
        _router.Register<Stats>(_ => called = true);
        _router.Dispose();

        _channel.RaiseMessage(Sample("Stats"));

        Assert.False(called);
    }
}
