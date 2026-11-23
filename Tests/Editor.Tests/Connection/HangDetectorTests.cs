using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Connection;

// ハングの検知（FR-EDT-15。21_通信と同期 3.4 節「ハングと孤児」）。偽の時計とデバッガの偽物で、時間のしきい値を確かめる。
public sealed class HangDetectorTests
{
    private readonly TestTimeProvider _time = new();
    private readonly FakeProcess _process = new();

    // 1 秒おきに、同じ frameIndex の心拍を送りながら、時刻を進める。
    private void AdvanceWithHeartbeats(HangDetector detector, int seconds, int frameIndex)
    {
        for (var i = 0; i < seconds; i++)
        {
            _time.Advance(TimeSpan.FromSeconds(1));
            detector.OnHeartbeat(frameIndex);
        }
    }

    // ロック順の逆転（manager → hang と hang → manager）を防ぐため、_process() は HangDetector の内部のロックの外で呼ぶ。
    // _process() の中から別スレッドで OnHeartbeat（内部のロックを取る）を呼んで待つ。ロックを持ったまま呼ぶと、ここで詰まる。
    [Fact]
    public void ProcessProvider_IsCalledOutsideTheInternalLock()
    {
        HangDetector? detector = null;
        var reentered = false;
        IRuntimeProcess? Provider()
        {
            var task = Task.Run(() => detector!.OnHeartbeat(frameIndex: 1));
            reentered = task.Wait(TimeSpan.FromSeconds(5));
            return _process;
        }
        detector = new HangDetector(_time, Provider, new FakeDebuggerProbe(attached: false));
        _time.Advance(TimeSpan.FromSeconds(4));

        _ = detector.State;

        Assert.True(reentered);
    }

    [Fact]
    public void NoHeartbeatForThreeSeconds_IsNotResponding_AndNeverKillsTheProcess()
    {
        var detector = new HangDetector(_time, _process, new FakeDebuggerProbe(attached: false));
        detector.OnHeartbeat(frameIndex: 10);
        _time.Advance(TimeSpan.FromSeconds(2.9));
        Assert.Equal(HangState.Responsive, detector.State);
        _time.Advance(TimeSpan.FromSeconds(0.2));

        Assert.Equal(HangState.NotResponding, detector.State);
        _time.Advance(TimeSpan.FromMinutes(5));
        Assert.False(_process.WasKilled);
    }

    [Fact]
    public void HeartbeatWithoutFrameProgressForTenSeconds_IsMainLoopStalled()
    {
        var detector = new HangDetector(_time, _process, new FakeDebuggerProbe(attached: false));
        detector.OnHeartbeat(frameIndex: 10);
        AdvanceWithHeartbeats(detector, 9, frameIndex: 10);
        Assert.Equal(HangState.Responsive, detector.State);

        AdvanceWithHeartbeats(detector, 1, frameIndex: 10);

        Assert.Equal(HangState.MainLoopStalled, detector.State);
        Assert.False(_process.WasKilled);
    }

    [Fact]
    public void FrameProgress_KeepsTheRuntimeResponsive()
    {
        var detector = new HangDetector(_time, _process, new FakeDebuggerProbe(attached: false));
        for (var frame = 1; frame <= 30; frame++)
        {
            _time.Advance(TimeSpan.FromSeconds(1));
            detector.OnHeartbeat(frame);
        }

        Assert.Equal(HangState.Responsive, detector.State);
    }

    [Fact]
    public void BusyNotice_ExtendsTheWait()
    {
        var detector = new HangDetector(_time, _process, new FakeDebuggerProbe(attached: false));
        // シェーダのコンパイルなど。30 秒待ってほしい。
        detector.OnHeartbeat(frameIndex: 10, busyMilliseconds: 30000);
        AdvanceWithHeartbeats(detector, 29, frameIndex: 10);
        Assert.Equal(HangState.Responsive, detector.State);

        AdvanceWithHeartbeats(detector, 2, frameIndex: 10);

        Assert.Equal(HangState.MainLoopStalled, detector.State);
    }

    [Fact]
    public void BusyNoticeWithoutLength_WaitsSixtySeconds()
    {
        var detector = new HangDetector(_time, _process, new FakeDebuggerProbe(attached: false));
        detector.OnHeartbeat(frameIndex: 10, busyMilliseconds: HangDetector.BusyUnknown);
        AdvanceWithHeartbeats(detector, 59, frameIndex: 10);
        Assert.Equal(HangState.Responsive, detector.State);

        AdvanceWithHeartbeats(detector, 2, frameIndex: 10);

        Assert.Equal(HangState.MainLoopStalled, detector.State);
    }

    [Fact]
    public void AttachedDebugger_IsStoppedInDebugger()
    {
        var detector = new HangDetector(_time, _process, new FakeDebuggerProbe(attached: true));
        detector.OnHeartbeat(frameIndex: 10);
        _time.Advance(TimeSpan.FromSeconds(3.1));

        Assert.Equal(HangState.StoppedInDebugger, detector.State);
        Assert.False(_process.WasKilled);
    }

    [Fact]
    public void Wait_StartsCountingAgain()
    {
        var detector = new HangDetector(_time, _process, new FakeDebuggerProbe(attached: false));
        detector.OnHeartbeat(frameIndex: 10);
        _time.Advance(TimeSpan.FromSeconds(3.1));
        Assert.Equal(HangState.NotResponding, detector.State);

        detector.Wait();

        Assert.Equal(HangState.Responsive, detector.State);
        _time.Advance(TimeSpan.FromSeconds(3.1));
        Assert.Equal(HangState.NotResponding, detector.State);
    }

    [Fact]
    public void StateChanged_IsRaisedByThePollingTimer()
    {
        var detector = new HangDetector(_time, _process, new FakeDebuggerProbe(attached: false));
        var states = new List<HangState>();
        detector.StateChanged += states.Add;
        detector.OnHeartbeat(frameIndex: 10);

        _time.Advance(TimeSpan.FromSeconds(4));
        detector.OnHeartbeat(frameIndex: 11);

        Assert.Equal([HangState.NotResponding, HangState.Responsive], states);
    }

    [Fact]
    public void HeartbeatMessages_FromTheChannel_AreRead()
    {
        var detector = new HangDetector(_time, _process, new FakeDebuggerProbe(attached: false));
        var channel = new FakeRuntimeChannel();
        detector.Attach(channel);
        for (var frame = 1; frame <= 5; frame++)
        {
            _time.Advance(TimeSpan.FromSeconds(1));
            channel.RaiseMessage(SDEngine.Editor.Core.Protocol.Envelope.Create(
                SDEngine.Editor.Core.Protocol.EnvelopeKind.Event,
                SDEngine.Editor.Core.Protocol.Heartbeat.MessageType,
                new SDEngine.Editor.Core.Protocol.Heartbeat { FrameIndex = frame }));
        }

        Assert.Equal(HangState.Responsive, detector.State);
    }
}
