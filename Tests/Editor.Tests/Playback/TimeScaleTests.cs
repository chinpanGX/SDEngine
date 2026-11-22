using SDEngine.Editor.Core.Playback;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Playback;

// Time Scale の数値欄の値（FR-TIME-03。0〜4、既定 1、ランタイムへの送信）
public sealed class TimeScaleTests
{
    [Theory]
    [InlineData(-1.0f, 0.0f)]
    [InlineData(1.0f, 1.0f)]
    [InlineData(9.0f, 4.0f)]
    public void TimeScale_IsClampedToZeroToFour(float input, float expected)
    {
        var viewModel = new PlaybackViewModel(_ => { });
        viewModel.TimeScale = input;
        Assert.Equal(expected, viewModel.TimeScale);
    }

    [Fact]
    public void TimeScale_DefaultsToOne_AndSendsSetTimeScaleWhenChanged()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var viewModel = new PlaybackViewModel(channel);
        Assert.Equal(1.0, viewModel.TimeScale);
        Assert.Empty(channel.Sent<SetTimeScale>());

        viewModel.TimeScale = 2.5;
        Assert.Equal(2.5f, channel.Sent<SetTimeScale>().Single().TimeScale);
        Assert.Equal(EnvelopeKind.Command,channel.SentEnvelopes.Single(e => e.Type == "SetTimeScale").Kind);

        // 同じ値を入れ直しても送らない。
        viewModel.TimeScale = 2.5;
        Assert.Single(channel.Sent<SetTimeScale>());
    }

    [Fact]
    public void TimeScale_SendsTheClampedValue()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var viewModel = new PlaybackViewModel(channel);
        viewModel.TimeScale = 9.0;
        Assert.Equal(4.0f, channel.Sent<SetTimeScale>().Single().TimeScale);
        // 丸めたあとの値が今と同じなら、送らない。
        viewModel.TimeScale = 12.0;
        Assert.Single(channel.Sent<SetTimeScale>());
    }

    [Fact]
    public void TimeScale_NotANumber_IsIgnored()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var viewModel = new PlaybackViewModel(channel);
        viewModel.TimeScale = double.NaN;
        Assert.Equal(1.0, viewModel.TimeScale);
        Assert.Empty(channel.Sent<SetTimeScale>());
    }

    [Fact]
    public void TimeScale_IsResentOnReconnect_WhenNotOne()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var viewModel = new PlaybackViewModel(channel);
        viewModel.TimeScale = 2.0;
        channel.RaiseDisconnected();
        channel.RaiseConnected();
        var sent = channel.Sent<SetTimeScale>();
        Assert.Equal(2, sent.Count);
        Assert.Equal(2.0f, sent[^1].TimeScale);
    }

    [Fact]
    public void TimeScale_IsNotResentOnReconnect_WhenOne()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var viewModel = new PlaybackViewModel(channel);
        viewModel.TimeScale = 2.0;
        viewModel.TimeScale = 1.0;
        channel.RaiseDisconnected();
        channel.RaiseConnected();
        Assert.Equal(2, channel.Sent<SetTimeScale>().Count); // 2.0 と、1.0 に戻した分だけ
        Assert.Equal(1.0f, channel.LastSent<SetTimeScale>().TimeScale);
    }
}
