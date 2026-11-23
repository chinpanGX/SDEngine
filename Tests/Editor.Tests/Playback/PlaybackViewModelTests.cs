using SDEngine.Editor.Core.Playback;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Playback;

// 受け入れ条件 1（FR-TIME-01。エディタから送る命令）
public sealed class PlaybackViewModelTests
{
    [Fact]
    public void Step_IsEnabledOnlyWhilePaused_AndSendsStepFrame()
    {
        var sent = new List<Envelope>();
        var viewModel = new PlaybackViewModel(sent.Add);
        Assert.False(viewModel.StepCommand.CanExecute(null));
        viewModel.OnPlayStateChanged("paused");
        Assert.True(viewModel.StepCommand.CanExecute(null));
        viewModel.StepCommand.Execute(null);
        Assert.Equal("SetPlayState", sent.Single().Type);
        Assert.True(sent.Single().Body["stepFrame"]!.GetValue<bool>());
        Assert.Equal("paused", sent.Single().Body["state"]!.GetValue<string>());
    }

    [Fact]
    public void PlayAndPause_SendTheStateAndAreEnabledByTheConfirmedState()
    {
        var sent = new List<Envelope>();
        var viewModel = new PlaybackViewModel(sent.Add);
        Assert.True(viewModel.PlayCommand.CanExecute(null));
        Assert.False(viewModel.PauseCommand.CanExecute(null));

        viewModel.PlayCommand.Execute(null);
        Assert.Equal("playing", sent[^1].ReadBody<SetPlayState>().State);
        Assert.False(sent[^1].ReadBody<SetPlayState>().StepFrame);
        // 表示の状態は、ランタイムの PlayStateChanged が来るまで変わらない。
        Assert.Equal("stopped", viewModel.State);

        viewModel.OnPlayStateChanged("playing");
        // 再生中に再生のコマンドを押すと停止になる（FR-TIME-02）。
        Assert.True(viewModel.PlayCommand.CanExecute(null));
        Assert.True(viewModel.PauseCommand.CanExecute(null));
        Assert.False(viewModel.StepCommand.CanExecute(null));
        viewModel.PauseCommand.Execute(null);
        Assert.Equal("paused", sent[^1].ReadBody<SetPlayState>().State);
    }

    [Fact]
    public void PlayStateChanged_UpdatesTheStateAndRaisesCanExecuteChanged()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var viewModel = new PlaybackViewModel(channel);
        using var router = new RuntimeEventRouter(channel);
        viewModel.Attach(router);
        var raised = 0;
        viewModel.StepCommand.CanExecuteChanged += (_, _) => raised++;
        var changed = new List<string?>();
        viewModel.PropertyChanged += (_, e) => changed.Add(e.PropertyName);

        channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, PlayStateChanged.MessageType,
            new PlayStateChanged { State = "paused", FrameIndex = 7 }));
        Assert.Equal("paused", viewModel.State);
        Assert.True(viewModel.StepCommand.CanExecute(null));
        Assert.Equal(1, raised);
        Assert.Contains("State", changed);
    }

    [Fact]
    public void UnknownState_IsIgnored()
    {
        var viewModel = new PlaybackViewModel(_ => { });
        viewModel.OnPlayStateChanged("rewind");
        Assert.Equal("stopped", viewModel.State);
    }

    [Fact]
    public void WhenTheChannelIsNotConnected_NothingIsSent_AndDisconnectReturnsToStopped()
    {
        var channel = new FakeRuntimeChannel(connected: false);
        var viewModel = new PlaybackViewModel(channel);
        viewModel.PlayCommand.Execute(null);
        Assert.Empty(channel.SentEnvelopes);

        viewModel.OnPlayStateChanged("playing");
        channel.RaiseConnected();
        channel.RaiseDisconnected();
        Assert.Equal("stopped", viewModel.State);
    }
}
