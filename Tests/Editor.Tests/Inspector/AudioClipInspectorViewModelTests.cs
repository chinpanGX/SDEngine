using System.Text.Json;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Audio;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Inspector;

/// <summary>音のアセットの Inspector。問い合わせの答えの表示、失敗の理由、試し聞きの命令。</summary>
public sealed class AudioClipInspectorViewModelTests
{
    private const string ClipPath = "Assets/Audio/sine.wav";
    private const string ClipGuid = "000000000000000000000000000000c4";
    private const string DisconnectedText = "ランタイムを起動すると表示する";
    private static readonly TimeSpan WaitLimit = TimeSpan.FromSeconds(10);

    // C++ のテストと共有する、問い合わせの答えの見本。
    private static readonly JsonObject SharedResults =
        JsonNode.Parse(RepoFile.ReadTestData("audio_clip_results.json"))!.AsObject();

    private static QueryAudioClipResult Sample(string name)
    {
        return SharedResults[name]!.Deserialize<QueryAudioClipResult>()!;
    }

    private static void WaitFor(Func<bool> condition)
    {
        // 答えを待つ側の続きは、スレッドプールで動く。
        Assert.True(SpinWait.SpinUntil(condition, WaitLimit));
    }

    private static List<long> QueryCorrs(FakeRuntimeChannel channel)
    {
        return [.. channel.SentEnvelopes.Where(envelope => envelope.Type == QueryAudioClip.MessageType).Select(envelope => envelope.Corr!.Value)];
    }

    private static void Answer(FakeRuntimeChannel channel, long corr, QueryAudioClipResult result)
    {
        channel.RaiseMessage(
            Envelope.Create(EnvelopeKind.Response, QueryAudioClipResult.MessageType, result) with { Corr = corr, Ok = true });
    }

    private static void RaiseReady(FakeRuntimeChannel channel)
    {
        channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, RuntimeReady.MessageType, new RuntimeReady()));
    }

    private static void RaiseEnded(FakeRuntimeChannel channel, int previewId, string error = "")
    {
        channel.RaiseMessage(Envelope.Create(
            EnvelopeKind.Event, AudioPreviewEnded.MessageType, new AudioPreviewEnded { PreviewId = previewId, Error = error }));
    }

    private static int CountStops(FakeRuntimeChannel channel)
    {
        return channel.SentEnvelopes.Count(envelope => envelope.Type == StopAudioPreview.MessageType);
    }

    /// <summary>値が出て、ボタンを押せる状態にする。</summary>
    private static AudioClipInspectorViewModel CreateShown(FakeRuntimeChannel channel, RuntimeQueryService queries)
    {
        var viewModel = new AudioClipInspectorViewModel(ClipPath, ClipGuid, channel, queries);
        AnswerLast(channel, viewModel);
        return viewModel;
    }

    private static void AnswerLast(FakeRuntimeChannel channel, AudioClipInspectorViewModel viewModel)
    {
        Answer(channel, QueryCorrs(channel)[^1], Sample("sine440_mono.wav"));
        WaitFor(() => viewModel.TogglePreviewCommand.CanExecute(null));
    }

    [Theory]
    [InlineData("sine440_mono.wav")]
    [InlineData("sine440_mono.ogg")]
    [InlineData("sine440_mono.mp3")]
    [InlineData("sine440_mono.flac")]
    public void AudioClip_ShowsLengthFrequencyChannelsAndPeaks(string name)
    {
        var channel = new FakeRuntimeChannel(connected: true);
        using var queries = new RuntimeQueryService(channel);
        using var viewModel = new AudioClipInspectorViewModel(ClipPath, ClipGuid, channel, queries);
        Assert.Equal("Audio Clip", viewModel.KindName);
        Assert.Equal(ClipGuid, Assert.Single(channel.Sent<QueryAudioClip>()).Guid);
        Assert.Empty(viewModel.Peaks);
        Assert.False(viewModel.TogglePreviewCommand.CanExecute(null));

        var sample = Sample(name);
        Answer(channel, QueryCorrs(channel)[0], sample);
        WaitFor(() => viewModel.TogglePreviewCommand.CanExecute(null));

        Assert.Equal("0:01.000", viewModel.LengthText);
        Assert.Equal("48000 Hz", viewModel.FrequencyText);
        Assert.Equal("Mono", viewModel.ChannelText);
        Assert.Equal(256, viewModel.Peaks.Count);
        Assert.Equal(sample.Peaks, viewModel.Peaks);
        Assert.Equal(string.Empty, viewModel.ErrorText);
    }

    [Fact]
    public void AudioClip_AsksAgainOnRuntimeReady_AndDropsTheOldAnswer()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        using var queries = new RuntimeQueryService(channel);
        using var viewModel = new AudioClipInspectorViewModel(ClipPath, ClipGuid, channel, queries);
        RaiseReady(channel);
        var corrs = QueryCorrs(channel);
        Assert.Equal(2, corrs.Count);

        Answer(channel, corrs[0], Sample("broken.wav"));
        Answer(channel, corrs[1], Sample("sine440_mono.wav"));
        WaitFor(() => viewModel.TogglePreviewCommand.CanExecute(null));
        Assert.Equal("0:01.000", viewModel.LengthText);
        Assert.Equal(string.Empty, viewModel.ErrorText);
    }

    [Fact]
    public void AudioClip_ClearsTheReason_OnRuntimeReady()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        using var queries = new RuntimeQueryService(channel);
        using var viewModel = new AudioClipInspectorViewModel(ClipPath, ClipGuid, channel, queries);
        Answer(channel, QueryCorrs(channel)[0], Sample("broken.wav"));
        WaitFor(() => viewModel.ErrorText.Length > 0);

        RaiseReady(channel);
        Assert.Equal(string.Empty, viewModel.ErrorText);
        Assert.Equal(2, QueryCorrs(channel).Count);
    }

    [Fact]
    public async Task AudioClip_SharesTheQueryService()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        using var queries = new RuntimeQueryService(channel);
        var nodeTree = queries.AskAsync<QueryNodeTree, QueryNodeTreeResult>(
            QueryNodeTree.MessageType, new QueryNodeTree { Guid = ClipGuid }, WaitLimit);
        using var viewModel = new AudioClipInspectorViewModel(ClipPath, ClipGuid, channel, queries);
        var nodeCorr = channel.SentEnvelopes.Single(envelope => envelope.Type == QueryNodeTree.MessageType).Corr!.Value;
        var clipCorr = QueryCorrs(channel)[0];
        Assert.NotEqual(nodeCorr, clipCorr);

        // 送った順と逆に答える。
        Answer(channel, clipCorr, Sample("sine440_mono.wav"));
        channel.RaiseMessage(Envelope.Create(
            EnvelopeKind.Response, QueryNodeTreeResult.MessageType, new QueryNodeTreeResult { Found = true }) with { Corr = nodeCorr, Ok = true });

        Assert.True((await nodeTree).Found);
        WaitFor(() => viewModel.TogglePreviewCommand.CanExecute(null));
        Assert.Equal("48000 Hz", viewModel.FrequencyText);
    }

    [Fact]
    public void AudioClip_ShowsTheReason_ForABrokenFile()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        using var queries = new RuntimeQueryService(channel);
        using var viewModel = new AudioClipInspectorViewModel(ClipPath, ClipGuid, channel, queries);
        var broken = Sample("broken.wav");
        Answer(channel, QueryCorrs(channel)[0], broken);
        WaitFor(() => viewModel.ErrorText.Length > 0);
        Assert.Equal(broken.Error, viewModel.ErrorText);
        Assert.Equal("ファイルが途中で切れているか、壊れている", viewModel.ErrorText);
        Assert.Empty(viewModel.Peaks);
        Assert.Equal(string.Empty, viewModel.LengthText);
        Assert.False(viewModel.TogglePreviewCommand.CanExecute(null));

        channel.RaiseDisconnected();
        Assert.Equal(DisconnectedText, viewModel.ErrorText);
        Assert.False(viewModel.TogglePreviewCommand.CanExecute(null));

        // つながっていないときに作っても、問い合わせずに案内を出す。
        var offline = new FakeRuntimeChannel();
        using var offlineQueries = new RuntimeQueryService(offline);
        using var offlineViewModel = new AudioClipInspectorViewModel(ClipPath, ClipGuid, offline, offlineQueries);
        Assert.Equal(DisconnectedText, offlineViewModel.ErrorText);
        Assert.Empty(offline.SentEnvelopes);
        Assert.False(offlineViewModel.TogglePreviewCommand.CanExecute(null));
    }

    [Fact]
    public void AudioClip_Disconnecting_ClearsTheValuesAndThePreview()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        using var queries = new RuntimeQueryService(channel);
        using var viewModel = CreateShown(channel, queries);
        viewModel.TogglePreviewCommand.Execute(null);
        channel.Clear();

        channel.RaiseDisconnected();
        Assert.False(viewModel.IsPreviewing);
        Assert.Empty(viewModel.Peaks);
        Assert.Equal(DisconnectedText, viewModel.ErrorText);
        Assert.Empty(channel.SentEnvelopes);
    }

    [Fact]
    public void Preview_SendsStartAndStop()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        using var queries = new RuntimeQueryService(channel);
        using var viewModel = CreateShown(channel, queries);
        Assert.Equal("Play", viewModel.PreviewText);

        viewModel.TogglePreviewCommand.Execute(null);
        Assert.Equal(ClipGuid, Assert.Single(channel.Sent<PlayAudioPreview>()).Guid);
        Assert.Equal(0, CountStops(channel));
        Assert.True(viewModel.IsPreviewing);
        Assert.Equal("Stop", viewModel.PreviewText);

        viewModel.TogglePreviewCommand.Execute(null);
        Assert.Single(channel.Sent<PlayAudioPreview>());
        Assert.Equal(1, CountStops(channel));
        Assert.False(viewModel.IsPreviewing);
        Assert.Equal("Play", viewModel.PreviewText);
    }

    [Fact]
    public void Preview_CanRetryAfterAFailure()
    {
        const string Reason = "同時に鳴らせる音の数を超えた";
        var channel = new FakeRuntimeChannel(connected: true);
        using var queries = new RuntimeQueryService(channel);
        using var viewModel = CreateShown(channel, queries);
        viewModel.TogglePreviewCommand.Execute(null);
        var first = channel.LastSent<PlayAudioPreview>().PreviewId;

        RaiseEnded(channel, first, Reason);
        Assert.Equal(Reason, viewModel.ErrorText);
        Assert.Equal("Play", viewModel.PreviewText);
        Assert.True(viewModel.TogglePreviewCommand.CanExecute(null));
        Assert.Equal(256, viewModel.Peaks.Count);

        viewModel.TogglePreviewCommand.Execute(null);
        Assert.Equal(2, channel.Sent<PlayAudioPreview>().Count);
        Assert.Equal(string.Empty, viewModel.ErrorText);
        Assert.NotEqual(first, channel.LastSent<PlayAudioPreview>().PreviewId);
        Assert.True(viewModel.IsPreviewing);
    }

    [Theory]
    [InlineData(true, 1)]
    [InlineData(false, 0)]
    public void Preview_SelectingAnotherAsset_SendsStop(bool previews, int expectedStops)
    {
        var channel = new FakeRuntimeChannel(connected: true);
        using var queries = new RuntimeQueryService(channel);
        var selection = new AssetSelectionService();
        using var inspector = new InspectorViewModel(
            new SceneDocument(), new SelectionService(), new UndoStack(), SampleScenes.LoadSchema(), assetSelection: selection,
            audioClipOpener: path => new AudioClipInspectorViewModel(path, ClipGuid, channel, queries));
        selection.Select(ClipPath);
        var viewModel = Assert.IsType<AudioClipInspectorViewModel>(inspector.AssetInfo);
        AnswerLast(channel, viewModel);
        if (previews)
        {
            viewModel.TogglePreviewCommand.Execute(null);
        }

        selection.Select("Assets/Scenes/Other.scene");
        Assert.IsType<SceneAssetInspectorViewModel>(inspector.AssetInfo);
        Assert.Equal(expectedStops, CountStops(channel));

        // 外したあとの知らせと RuntimeReady では、何も送らない。
        var sentCount = channel.SentEnvelopes.Count;
        RaiseReady(channel);
        Assert.Equal(sentCount, channel.SentEnvelopes.Count);
    }

    // Project の一覧から選ぶ経路。ダブルクリックで開けない種類（Texture）を 1 回クリックしても止まる。
    [Fact]
    public void Preview_SelectingAnotherKindInTheProjectList_SendsStop()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        using var queries = new RuntimeQueryService(channel);
        var selection = new AssetSelectionService();
        var project = new SDEngine.Editor.Core.Project.ProjectViewModel(new InMemoryAssetFileSystem(ClipPath, "Assets/Audio/Wood.png"))
        {
            AssetSelection = selection,
        };
        project.NavigateCommand.Execute("Assets/Audio");
        using var inspector = new InspectorViewModel(
            new SceneDocument(), new SelectionService(), new UndoStack(), SampleScenes.LoadSchema(), assetSelection: selection,
            audioClipOpener: path => new AudioClipInspectorViewModel(path, ClipGuid, channel, queries));
        project.SelectItem(project.Items.Single(item => item.Name == "sine"));
        var viewModel = Assert.IsType<AudioClipInspectorViewModel>(inspector.AssetInfo);
        AnswerLast(channel, viewModel);
        viewModel.TogglePreviewCommand.Execute(null);
        Assert.Equal(0, CountStops(channel));

        project.SelectItem(project.Items.Single(item => item.Name == "Wood"));

        Assert.Null(inspector.AssetInfo);
        Assert.Equal(1, CountStops(channel));
    }

    [Fact]
    public void Preview_IgnoresTheEndOfAnOlderPreview()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        using var queries = new RuntimeQueryService(channel);
        using var viewModel = CreateShown(channel, queries);
        viewModel.TogglePreviewCommand.Execute(null);
        var older = channel.LastSent<PlayAudioPreview>().PreviewId;
        viewModel.TogglePreviewCommand.Execute(null);
        viewModel.TogglePreviewCommand.Execute(null);
        var current = channel.LastSent<PlayAudioPreview>().PreviewId;
        Assert.NotEqual(older, current);

        RaiseEnded(channel, older);
        Assert.True(viewModel.IsPreviewing);
        RaiseEnded(channel, current);
        Assert.False(viewModel.IsPreviewing);
        Assert.Equal(string.Empty, viewModel.ErrorText);
    }
}
