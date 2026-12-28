using SDEngine.Editor.Core.Playback;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Playback;

// 再生を始める前に、編集中のシーンのパスをランタイムへ送る。
public sealed class PlaySceneTests
{
    [Theory]
    [InlineData(@"C:\proj\Assets\Scenes\A.scene", false, "Assets/Scenes/A.scene")]
    [InlineData(null, false, "")]
    [InlineData("", false, "")]
    [InlineData(@"C:\proj\Assets\Scenes\A.scene", true, "")]
    [InlineData(@"C:\proj2\Assets\A.scene", false, "")]
    [InlineData(@"D:\A.scene", false, "")]
    [InlineData(@"C:\proj", false, "")]
    public void PlayScenePathIsRelativeToTheProject(string? sceneFilePath, bool isPrefabOpen, string expected)
    {
        Assert.Equal(expected, PlayScenePath.Resolve(@"C:\proj", sceneFilePath, isPrefabOpen));
    }

    [Fact]
    public void PlaySceneIsSentBeforePlaying()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var viewModel = new PlaybackViewModel(channel);
        viewModel.SendPlaySceneFrom(() => PlayScenePath.Resolve(@"C:\proj", @"C:\proj\Assets\Scenes\A.scene", false));

        viewModel.PlayCommand.Execute(null);
        viewModel.OnPlayStateChanged(PlaybackViewModel.Playing);
        viewModel.PauseCommand.Execute(null);
        viewModel.OnPlayStateChanged(PlaybackViewModel.Paused);
        // 一時停止からの再開では、シーンのパスを送らない。
        viewModel.PlayCommand.Execute(null);

        Assert.Equal(
            [SetPlayScene.MessageType, SetPlayState.MessageType, SetPlayState.MessageType, SetPlayState.MessageType],
            channel.SentEnvelopes.Select(envelope => envelope.Type));
        Assert.Equal("Assets/Scenes/A.scene", channel.SentEnvelopes[0].ReadBody<SetPlayScene>().Path);
        Assert.Equal(
            [PlaybackViewModel.Playing, PlaybackViewModel.Paused, PlaybackViewModel.Playing],
            channel.SentEnvelopes.Skip(1).Select(envelope => envelope.ReadBody<SetPlayState>().State));
    }

    [Fact]
    public void WithoutAScenePathSource_OnlyThePlayStateIsSent()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var viewModel = new PlaybackViewModel(channel);

        viewModel.PlayCommand.Execute(null);

        Assert.Equal([SetPlayState.MessageType], channel.SentEnvelopes.Select(envelope => envelope.Type));
    }
}
