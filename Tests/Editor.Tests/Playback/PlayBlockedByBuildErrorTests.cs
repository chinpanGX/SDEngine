using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Playback;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Scripts;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Playback;

// 直近のスクリプトのビルドが失敗している間は、再生を始めない。
public sealed class PlayBlockedByBuildErrorTests : IDisposable
{
    private readonly string _projectDir = Path.Combine(Path.GetTempPath(), "SDEnginePlayBlocked_" + Guid.NewGuid().ToString("N"));
    private readonly FakeRuntimeChannel _channel = new(connected: true);
    private readonly FakeFileChangeSource _source = new();
    private readonly ScriptChangeRecorder _recorder;
    private readonly ScriptBuildCoordinator _coordinator;
    private readonly LogStore _logs = new();
    private readonly PlaybackViewModel _viewModel;
    private ScriptBuildResult _nextResult = new([new ScriptBuildError("a.cpp", 1, "x")], []);

    public PlayBlockedByBuildErrorTests()
    {
        _recorder = new ScriptChangeRecorder(_source);
        _coordinator = new ScriptBuildCoordinator(_recorder, _projectDir, _ => _nextResult);
        _viewModel = new PlaybackViewModel(_channel);
        _viewModel.BlockPlayWhile(() => _coordinator.HasBuildFailed, message => _logs.AddEditorEntry(LogLevel.Error, message));
    }

    public void Dispose() => _recorder.Dispose();

    private void BuildAfterSave()
    {
        _source.Raise(new FileChange(Path.Combine(_projectDir, "Assets", "Player.cpp"), FileChangeKind.Changed));
        Assert.True(_coordinator.OnActivated());
    }

    private List<string> SentPlayStates() =>
        _channel.SentEnvelopes
            .Where(envelope => envelope.Type == SetPlayState.MessageType)
            .Select(envelope => envelope.ReadBody<SetPlayState>().State)
            .ToList();

    [Fact]
    public void Play_WhileBuildFailed_DoesNotStartAndLogsOneError()
    {
        BuildAfterSave();

        _viewModel.PlayCommand.Execute(null);

        Assert.Empty(SentPlayStates());
        Assert.Equal(PlaybackViewModel.Stopped, _viewModel.State);
        var error = Assert.Single(_logs.Entries, entry => entry.Level == LogLevel.Error);
        Assert.Equal("スクリプトのビルドエラーを直すまで、再生を始められません", error.Message);
        // ボタンは押せる状態のまま Error を出す。
        Assert.True(_viewModel.PlayCommand.CanExecute(null));
    }

    [Fact]
    public void Play_AfterBuildSucceeds_StartsPlaying()
    {
        BuildAfterSave();
        _viewModel.PlayCommand.Execute(null);

        _nextResult = new ScriptBuildResult([], []);
        BuildAfterSave();
        _viewModel.PlayCommand.Execute(null);

        Assert.Equal(["playing"], SentPlayStates());
    }
}
