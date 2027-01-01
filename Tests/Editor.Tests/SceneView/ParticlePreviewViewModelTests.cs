using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.SceneView;

// 試し再生の小さな窓。ボタンと速さは命令を 1 つずつ送り、表示はランタイムの知らせだけで決まる。
public sealed class ParticlePreviewViewModelTests
{
    private const string ScenePath = "Tests/Data/Particles/all_fields.scene";

    private static (FakeRuntimeChannel Channel, SceneViewViewModel View) Build(SelectionService? selection = null)
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var view = new SceneViewViewModel(selection ?? new SelectionService(), channel);
        view.Attach(new RuntimeEventRouter(channel), new FakeEditorFocus(() => { }));
        return (channel, view);
    }

    private static Envelope State(bool isActive, float time = 0f, float speed = 1f, string playState = "playing")
    {
        return Envelope.Create(
            EnvelopeKind.Event,
            ParticlePreviewState.MessageType,
            new ParticlePreviewState { IsActive = isActive, PlayState = playState, Time = time, Speed = speed });
    }

    [Fact]
    public void EachButton_SendsOneCommand()
    {
        var (channel, view) = Build();
        var preview = view.ParticlePreview;

        preview.PlayCommand.Execute(null);
        preview.PauseCommand.Execute(null);
        preview.RestartCommand.Execute(null);
        preview.StopCommand.Execute(null);

        Assert.Equal(["play", "pause", "restart", "stop"], channel.Sent<ControlParticlePreview>().Select(message => message.Action));
        Assert.Empty(channel.Sent<SetParticlePreviewSpeed>());

        preview.Speed = 2f;
        preview.Speed = 2f;

        Assert.Equal([2f], channel.Sent<SetParticlePreviewSpeed>().Select(message => message.Speed));
        Assert.Equal(4, channel.Sent<ControlParticlePreview>().Count);
    }

    [Fact]
    public void Speed_OutOfRange_ShowsTheRealSpeed()
    {
        var (channel, view) = Build();
        var preview = view.ParticlePreview;
        var changes = 0;
        preview.PropertyChanged += (_, e) => changes += e.PropertyName == nameof(ParticlePreviewViewModel.Speed) ? 1 : 0;

        var shown = new List<float>();
        foreach (var value in new[] { 1000f, 1000f, -1f, -1f, float.NaN, float.PositiveInfinity })
        {
            preview.Speed = value;
            shown.Add(preview.Speed);
        }

        Assert.Equal([100f, 100f, 0f, 0f, 0f, 0f], shown);
        Assert.Equal([100f, 0f], channel.Sent<SetParticlePreviewSpeed>().Select(message => message.Speed));
        Assert.Equal(6, changes);
        Assert.Equal(100f, ParticlePreviewViewModel.MaxSpeed);
    }

    [Fact]
    public void TheState_ShowsTheTime()
    {
        var (channel, view) = Build();
        var preview = view.ParticlePreview;
        Assert.False(preview.IsVisible);
        Assert.Equal(1f, preview.Speed);

        channel.RaiseMessage(State(isActive: true, time: 1.234f, speed: 2f, playState: "paused"));

        Assert.True(preview.IsVisible);
        Assert.Equal("1.23", preview.TimeText);
        Assert.Equal(2f, preview.Speed);
        Assert.Equal("paused", preview.PlayState);
        // ランタイムがすでにその値なので、送り返さない。
        Assert.DoesNotContain(channel.SentEnvelopes, envelope => envelope.Type is ControlParticlePreview.MessageType or SetParticlePreviewSpeed.MessageType);

        channel.RaiseMessage(State(isActive: false));
        Assert.False(preview.IsVisible);

        channel.RaiseMessage(State(isActive: true, time: 3f));
        Assert.True(preview.IsVisible);
        channel.RaiseDisconnected();
        Assert.False(preview.IsVisible);
        Assert.Equal("0.00", preview.TimeText);
    }

    // 速さの欄は、フォーカスを外すまで値を送らない。再生中の知らせで Speed の通知が出ると、入力中の文字が元の値に戻る。
    [Fact]
    public void ATimeOnlyState_DoesNotNotifySpeed()
    {
        var (channel, view) = Build();
        var preview = view.ParticlePreview;
        channel.RaiseMessage(State(isActive: true, time: 0.1f));
        var names = new List<string?>();
        preview.PropertyChanged += (_, e) => names.Add(e.PropertyName);

        channel.RaiseMessage(State(isActive: true, time: 0.2f));
        channel.RaiseMessage(State(isActive: true, time: 0.3f));

        Assert.Equal([nameof(ParticlePreviewViewModel.TimeText), nameof(ParticlePreviewViewModel.TimeText)], names);

        channel.RaiseMessage(State(isActive: true, time: 0.3f, speed: 2f));

        Assert.Equal(nameof(ParticlePreviewViewModel.Speed), names[^1]);
        Assert.Equal(3, names.Count);
        Assert.Equal(2f, preview.Speed);
    }

    [Fact]
    public void ThePreview_DoesNotChangeTheScene()
    {
        var schema = SampleScenes.LoadSchema();
        var text = RepoFile.Read(ScenePath);
        var scene = new SceneDocument();
        scene.ReplaceAll(SceneYaml.Read(text, schema));
        scene.MarkSaved();
        var undo = new UndoStack();
        var selection = new SelectionService();
        var (channel, view) = Build(selection);
        var preview = view.ParticlePreview;
        var id = scene.Entities().First().Id;
        var before = SceneYaml.Write(scene, schema);
        Assert.False(scene.IsDirty);

        selection.Set([id], id);
        channel.RaiseMessage(State(isActive: true, time: 0.5f));
        preview.PlayCommand.Execute(null);
        preview.PauseCommand.Execute(null);
        preview.RestartCommand.Execute(null);
        preview.StopCommand.Execute(null);
        preview.Speed = 2f;
        channel.RaiseMessage(State(isActive: true, time: 1f, speed: 2f));
        selection.Clear();
        channel.RaiseMessage(State(isActive: false));

        Assert.Equal(5, channel.SentEnvelopes.Count(envelope => envelope.Type is ControlParticlePreview.MessageType or SetParticlePreviewSpeed.MessageType));
        Assert.Equal(before, SceneYaml.Write(scene, schema));
        Assert.False(scene.IsDirty);
        Assert.Equal(0, undo.UndoCount);
    }
}
