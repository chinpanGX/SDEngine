using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Playback;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Playback;

// FR-TIME-02: 停止の流れ（エディタ側）と、再生状態ごとの書き込み者の表（21 3.4 節）。
public sealed class PlayStopTests : IDisposable
{
    private readonly SchemaDocument _schema = SampleScenes.LoadSchema();
    private readonly FakeRuntimeChannel _channel = new(connected: true);
    private readonly TestTimeProvider _time = new();
    private readonly SyncSession _session;
    private readonly PlaybackViewModel _viewModel;

    public PlayStopTests()
    {
        var scene = SampleScenes.InspectorBasic(_schema);
        _session = new SyncSession(_channel, scene, _schema, null, _time);
        _viewModel = new PlaybackViewModel(_channel);
        _viewModel.AttachSync(_session);
        // 同期済みにする。
        _session.StartConnectSync();
        _channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, SyncApplied.MessageType, new SyncApplied { Epoch = 1 }));
    }

    public void Dispose() => _session.Dispose();

    [Fact]
    public void Stop_SendsStoppedThenRequestsFullResyncWithPlayStop()
    {
        _viewModel.OnPlayStateChanged("playing");
        var before = _channel.SentEnvelopes.Count;

        _viewModel.StopCommand.Execute(null);

        var sent = _channel.SentEnvelopes.Skip(before).ToList();
        Assert.Equal(SetPlayState.MessageType, sent[0].Type);
        Assert.Equal("stopped", sent[0].ReadBody<SetPlayState>().State);
        var begin = sent.First(envelope => envelope.Type == SyncBegin.MessageType);
        Assert.True(sent.IndexOf(begin) > 0);
        Assert.Equal(SyncReason.PlayStop, begin.ReadBody<SyncBegin>().Reason);
    }

    [Fact]
    public void PlayButton_WhilePlaying_Stops()
    {
        _viewModel.OnPlayStateChanged("playing");
        Assert.True(_viewModel.PlayCommand.CanExecute(null));
        var before = _channel.SentEnvelopes.Count;

        _viewModel.PlayCommand.Execute(null);

        var sent = _channel.SentEnvelopes.Skip(before).ToList();
        Assert.Equal("stopped", sent.First(envelope => envelope.Type == SetPlayState.MessageType).ReadBody<SetPlayState>().State);
        Assert.Contains(sent, envelope => envelope.Type == SyncBegin.MessageType);
    }

    [Fact]
    public void PlayButton_WhilePaused_ResumesWithoutResync()
    {
        _viewModel.OnPlayStateChanged("paused");
        var before = _channel.SentEnvelopes.Count;

        _viewModel.PlayCommand.Execute(null);

        var sent = _channel.SentEnvelopes.Skip(before).ToList();
        Assert.Equal("playing", sent.Single().ReadBody<SetPlayState>().State);
    }

    [Fact]
    public void PlayStateChanged_IsReflectedInTheSyncSession()
    {
        _viewModel.OnPlayStateChanged("playing");
        Assert.True(_session.IsPlaying);
        _viewModel.OnPlayStateChanged("stopped");
        Assert.False(_session.IsPlaying);
    }

    [Fact]
    public void DigestCheck_IsNotSentWhilePaused()
    {
        // 全体送りの直後の digest に答えて、次の確認を待つ状態にする。
        _channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, DigestResult.MessageType, new DigestResult { Epoch = 1, Seq = 0, Match = true }));
        var before = _channel.Sent<DigestCheck>().Count;
        _viewModel.OnPlayStateChanged("paused");
        _time.Advance(TimeSpan.FromSeconds(10));
        Assert.Equal(before, _channel.Sent<DigestCheck>().Count);
        _viewModel.OnPlayStateChanged("stopped");
        _time.Advance(TimeSpan.FromSeconds(10));
        Assert.True(_channel.Sent<DigestCheck>().Count > before);
    }

    [Theory]
    [InlineData("Stopped", true)]
    [InlineData("Playing", false)]
    [InlineData("Paused", false)]
    public void DigestCheck_IsAllowedOnlyWhenStopped(string state, bool allowed)
    {
        Assert.Equal(allowed, WriterPolicy.IsDigestCheckAllowed(state));
    }

    [Theory]
    [InlineData("stopped", false)]
    [InlineData("playing", true)]
    [InlineData("paused", false)]
    public void RuntimeSystemsWriteTheWorldOnlyWhilePlaying(string state, bool writes)
    {
        Assert.Equal(writes, WriterPolicy.RuntimeSystemsWriteWorld(state));
    }

    [Theory]
    [InlineData("stopped")]
    [InlineData("playing")]
    [InlineData("paused")]
    public void TheDocumentIsWrittenOnlyByTheEditor_AndUserEditsAreAlwaysSent(string state)
    {
        Assert.False(WriterPolicy.WritesRuntimeObservationToDocument(state));
        Assert.True(WriterPolicy.SendsUserEditsToRuntime(state));
    }
}
