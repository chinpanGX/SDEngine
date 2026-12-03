using System.Numerics;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.SceneView;

// ツールバーのカメラ速度の数値欄と、SetViewOptions（SceneViewOptions だけが、いつも今の値をすべて載せて送る）。
public sealed class SceneViewToolbarViewModelTests
{
    private static (FakeRuntimeChannel Channel, SceneViewViewModel View) Build(bool connected = true)
    {
        var channel = new FakeRuntimeChannel(connected);
        var view = new SceneViewViewModel(new SelectionService(), channel);
        view.Attach(new RuntimeEventRouter(channel), new FakeEditorFocus(() => { }));
        return (channel, view);
    }

    private static Envelope ViewCameraEvent(float speed)
    {
        return Envelope.Create(
            EnvelopeKind.Event,
            ViewCamera.MessageType,
            new ViewCamera
            {
                Pivot = ViewCameraState.WriteVector3(Vector3.Zero),
                Rotation = ViewCameraState.WriteQuaternion(Quaternion.Identity),
                Distance = 10f,
                Speed = speed,
            });
    }

    [Fact]
    public void SpeedChangedInTheRuntimeIsShownInTheToolbar()
    {
        var (channel, view) = Build();
        var changed = new List<string?>();
        view.Toolbar.PropertyChanged += (_, e) => changed.Add(e.PropertyName);

        channel.RaiseMessage(ViewCameraEvent(speed: 8f));

        Assert.Equal(8.0, view.Toolbar.CameraSpeed);
        Assert.Contains(nameof(SceneViewToolbarViewModel.CameraSpeed), changed);
        // ランタイムがすでにその値なので、送り返さない。
        Assert.Empty(channel.Sent<SetViewOptions>());
    }

    [Fact]
    public void TypingASpeedSendsCameraSpeed()
    {
        var (channel, view) = Build();

        view.Toolbar.CameraSpeed = 3;

        var sent = channel.LastSent<SetViewOptions>();
        Assert.Equal(3f, sent.CameraSpeed);
        Assert.Equal(SceneViewViewModel.SceneViewId, sent.ViewId);
        Assert.Equal(3.0, view.Toolbar.CameraSpeed);
    }

    [Fact]
    public void StatsIsOffByDefaultAndToggleSendsShowStats()
    {
        var (channel, view) = Build();
        Assert.False(view.Toolbar.ShowStats);

        view.Toolbar.ShowStats = true;
        Assert.True(channel.LastSent<SetViewOptions>().ShowStats);

        view.Toolbar.ShowStats = false;
        Assert.False(channel.LastSent<SetViewOptions>().ShowStats);
    }

    [Fact]
    public void ASpeedOutsideTheRangeIsRoundedIntoIt()
    {
        var (channel, view) = Build();

        view.Toolbar.CameraSpeed = 100000;
        Assert.Equal(SceneViewOptions.MaxCameraSpeed, channel.LastSent<SetViewOptions>().CameraSpeed);
        Assert.Equal((double)SceneViewOptions.MaxCameraSpeed, view.Toolbar.CameraSpeed);

        view.Toolbar.CameraSpeed = -1;
        Assert.Equal(SceneViewOptions.MinCameraSpeed, channel.LastSent<SetViewOptions>().CameraSpeed);
    }

    [Fact]
    public void ANotANumberIsIgnored()
    {
        var (channel, view) = Build();

        view.Toolbar.CameraSpeed = double.NaN;

        Assert.Empty(channel.Sent<SetViewOptions>());
        Assert.Equal((double)SceneViewOptions.DefaultCameraSpeed, view.Toolbar.CameraSpeed);
    }

    [Fact]
    public void TypingTheSameSpeedSendsNothing()
    {
        var (channel, view) = Build();

        view.Toolbar.CameraSpeed = SceneViewOptions.DefaultCameraSpeed;

        Assert.Empty(channel.Sent<SetViewOptions>());
    }

    [Fact]
    public void ViewOptionsAreSentWholeAgainAfterReconnecting()
    {
        var (channel, view) = Build(connected: false);

        // 止まっているあいだは送らない。
        view.Toolbar.CameraSpeed = 7;
        Assert.Empty(channel.Sent<SetViewOptions>());

        channel.RaiseConnected();

        var sent = Assert.Single(channel.Sent<SetViewOptions>());
        Assert.Equal(7f, sent.CameraSpeed);
        Assert.Equal(SceneViewViewModel.SceneViewId, sent.ViewId);
    }

    [Fact]
    public void ASpeedTheRuntimeChangedSurvivesTheNextWholeSend()
    {
        var (channel, view) = Build();
        channel.RaiseMessage(ViewCameraEvent(speed: 12f));

        // 別の設定（のちの要件が足す Gizmos など）を変えたときも、今の値をすべて送る。速度は、ランタイムが変えた値のまま。
        view.Options.Send();

        Assert.Equal(12f, channel.LastSent<SetViewOptions>().CameraSpeed);
    }

    [Fact]
    public void OnlySceneViewOptionsSendsSetViewOptions()
    {
        var (channel, view) = Build();

        view.Toolbar.CameraSpeed = 9;
        view.Options.CameraSpeed = 10;

        // どちらの変更も、SceneViewOptions の送信を通る（別の持ち主が送らない）。値は最後の 10。
        Assert.Equal(2, channel.Sent<SetViewOptions>().Count);
        Assert.Equal(10f, channel.LastSent<SetViewOptions>().CameraSpeed);
    }

    // 描画モードとデバッグ表示。

    [Fact]
    public void SelectingADebugViewSendsOneMessageWithAllTheValues()
    {
        var (channel, view) = Build();
        view.Toolbar.CameraSpeed = 3;
        channel.Clear();

        view.Toolbar.SelectedDebugViewMode = DebugViewMode.Albedo;

        var sent = Assert.Single(channel.Sent<SetViewOptions>());
        Assert.Equal(DebugViewMode.Albedo, sent.RenderMode.DebugViewMode);
        Assert.Equal(DrawMode.Shaded, sent.RenderMode.DrawMode);
        // いつも今の値をすべて載せる。
        Assert.Equal(3f, sent.CameraSpeed);
    }

    [Fact]
    public void SelectingADrawModeSendsOneMessageAndKeepsTheDebugView()
    {
        var (channel, view) = Build();
        view.Toolbar.SelectedDebugViewMode = DebugViewMode.Normal;
        channel.Clear();

        view.Toolbar.SelectedDrawMode = DrawMode.Wireframe;

        var sent = Assert.Single(channel.Sent<SetViewOptions>());
        Assert.Equal(DrawMode.Wireframe, sent.RenderMode.DrawMode);
        Assert.Equal(DebugViewMode.Normal, sent.RenderMode.DebugViewMode);
    }

    [Fact]
    public void AValueFromTheRuntimeUpdatesTheSelectionWithoutEcho()
    {
        var (channel, view) = Build();
        var changed = new List<string?>();
        view.Toolbar.PropertyChanged += (_, e) => changed.Add(e.PropertyName);

        channel.RaiseMessage(Envelope.Create(
            EnvelopeKind.Event,
            RenderModeChanged.MessageType,
            new RenderModeChanged
            {
                ViewId = SceneViewViewModel.SceneViewId,
                RenderMode = new RenderMode { DrawMode = DrawMode.ShadedWireframe, DebugViewMode = DebugViewMode.Normal },
            }));

        Assert.Equal(DebugViewMode.Normal, view.Toolbar.SelectedDebugViewMode);
        Assert.Equal(DrawMode.ShadedWireframe, view.Toolbar.SelectedDrawMode);
        Assert.Contains(nameof(SceneViewToolbarViewModel.SelectedDebugViewMode), changed);
        Assert.Empty(channel.Sent<SetViewOptions>());
    }

    [Fact]
    public void TheRenderModeIsSentAgainWhenTheRuntimeReconnects()
    {
        var (channel, view) = Build();
        view.Toolbar.SelectedDebugViewMode = DebugViewMode.Albedo;
        channel.Clear();

        channel.RaiseConnected();

        Assert.Equal(DebugViewMode.Albedo, channel.LastSent<SetViewOptions>().RenderMode.DebugViewMode);
    }
}
