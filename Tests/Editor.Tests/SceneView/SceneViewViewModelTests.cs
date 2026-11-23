using System.Numerics;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.SceneView;

// FR-SV-01: Scene View の ViewModel。パネルの大きさ（DIP）と DPI から物理ピクセルを出し、ViewAttach と ViewResize を送る。
public sealed class SceneViewViewModelTests
{
    [Theory]
    [InlineData(96, 800, 600, 800, 600)]
    [InlineData(144, 800, 600, 1200, 900)]
    [InlineData(144, 801, 601, 1202, 902)] // 端数は四捨五入（1201.5 → 1202、901.5 → 902）
    public void ResizeSendsPhysicalPixels(int dpi, double width, double height, int expectedWidth, int expectedHeight)
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var view = new SceneViewViewModel(new SelectionService(), channel);

        view.OnHostReady(hwnd: 0x1234, width, height, dpi);
        view.OnRuntimeReady();

        var attach = channel.LastSent<ViewAttach>();
        Assert.Equal((expectedWidth, expectedHeight), (attach.Width, attach.Height));
        Assert.Equal(0x1234, attach.ParentHwnd);
        Assert.Equal(dpi, attach.Dpi);
        Assert.Equal(SceneViewViewModel.SceneViewId, attach.ViewId);
    }

    [Fact]
    public void ViewAttachWaitsForBothTheHostAndRuntimeReady()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var view = new SceneViewViewModel(new SelectionService(), channel);

        view.OnHostReady(0x1234, 800, 600, 96);
        Assert.Empty(channel.Sent<ViewAttach>());

        channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, RuntimeReady.MessageType, new RuntimeReady()));

        Assert.Single(channel.Sent<ViewAttach>());
        Assert.True(view.IsAttached);
    }

    [Fact]
    public void ViewAttachWaitsUntilTheHostHasASize()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var view = new SceneViewViewModel(new SelectionService(), channel);
        view.OnRuntimeReady();

        view.OnHostReady(0x1234, 0, 0, 96);
        Assert.Empty(channel.Sent<ViewAttach>());

        view.OnSizeChanged(640, 480);
        var attach = channel.LastSent<ViewAttach>();
        Assert.Equal((640, 480), (attach.Width, attach.Height));
    }

    [Fact]
    public void ManySizeChangesSendOnlyTheNewest()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var view = new SceneViewViewModel(new SelectionService(), channel);
        view.OnHostReady(0x1234, 800, 600, 96);
        view.OnRuntimeReady();

        for (var i = 1; i <= 10; i++)
        {
            view.OnSizeChanged(800 + i * 10, 600 + i * 5);
        }

        Assert.Empty(channel.Sent<ViewResize>());
        Assert.True(view.FlushPendingResize());
        var resize = Assert.Single(channel.Sent<ViewResize>());
        Assert.Equal((900, 650), (resize.Width, resize.Height));
        Assert.False(view.FlushPendingResize());
        Assert.Single(channel.Sent<ViewResize>());
    }

    [Fact]
    public void ChangingBackToTheSentSizeSendsNothing()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var view = new SceneViewViewModel(new SelectionService(), channel);
        view.OnHostReady(0x1234, 800, 600, 96);
        view.OnRuntimeReady();

        view.OnSizeChanged(900, 700);
        view.OnSizeChanged(800, 600);

        Assert.False(view.FlushPendingResize());
        Assert.Empty(channel.Sent<ViewResize>());
    }

    [Fact]
    public void DpiChangeSendsTheNewPhysicalSize()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var view = new SceneViewViewModel(new SelectionService(), channel);
        view.OnHostReady(0x1234, 800, 600, 96);
        view.OnRuntimeReady();

        view.OnDpiChanged(144);

        Assert.True(view.FlushPendingResize());
        var resize = channel.LastSent<ViewResize>();
        Assert.Equal((1200, 900, 144), (resize.Width, resize.Height, resize.Dpi));
    }

    [Fact]
    public void StatusTextCountsAttachAndDetach()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var view = new SceneViewViewModel(new SelectionService(), channel);
        Assert.Equal("attach=0;detach=0", view.StatusText);

        view.OnHostReady(0x1234, 800, 600, 96);
        view.OnRuntimeReady();
        Assert.Equal("attach=1;detach=0", view.StatusText);

        view.OnHostDestroyed();
        Assert.Equal("attach=1;detach=1", view.StatusText);
        Assert.Single(channel.Sent<ViewDetach>());
    }

    [Fact]
    public void StatusTextChangeIsNotified()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var view = new SceneViewViewModel(new SelectionService(), channel);
        var changed = new List<string?>();
        view.PropertyChanged += (_, e) => changed.Add(e.PropertyName);

        view.OnHostReady(0x1234, 800, 600, 96);
        view.OnRuntimeReady();

        Assert.Contains(nameof(SceneViewViewModel.StatusText), changed);
    }

    [Fact]
    public void ReconnectingSendsViewAttachAgain()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var view = new SceneViewViewModel(new SelectionService(), channel);
        view.OnHostReady(0x1234, 800, 600, 96);
        view.OnRuntimeReady();

        channel.RaiseDisconnected();
        Assert.False(view.IsAttached);
        channel.RaiseConnected();
        channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, RuntimeReady.MessageType, new RuntimeReady()));

        Assert.Equal(2, channel.Sent<ViewAttach>().Count);
        Assert.Equal("attach=2;detach=0", view.StatusText);
    }

    [Fact]
    public void ARebuiltHostWithANewHwndAttachesAgainWithoutDetach()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var view = new SceneViewViewModel(new SelectionService(), channel);
        view.OnHostReady(0x1234, 800, 600, 96);
        view.OnRuntimeReady();

        view.OnHostReady(0x5678, 800, 600, 96);

        var attaches = channel.Sent<ViewAttach>();
        Assert.Equal([0x1234L, 0x5678L], attaches.Select(a => a.ParentHwnd));
        Assert.Empty(channel.Sent<ViewDetach>());
    }

    [Fact]
    public void NothingIsSentWhileDisconnected()
    {
        var channel = new FakeRuntimeChannel(connected: false);
        var view = new SceneViewViewModel(new SelectionService(), channel);
        view.OnHostReady(0x1234, 800, 600, 96);
        view.OnRuntimeReady();

        Assert.Empty(channel.SentEnvelopes);
        Assert.False(view.IsAttached);
    }

    [Fact]
    public void ViewLostWithParentLostWaitsForTheNextHostReady()
    {
        var (channel, view) = AttachedView();

        channel.RaiseMessage(LostEnvelope("ParentLost"));
        Assert.False(view.IsAttached);
        Assert.Single(channel.Sent<ViewAttach>());

        view.OnHostReady(0x1234, 800, 600, 96);
        Assert.Equal(2, channel.Sent<ViewAttach>().Count);
    }

    [Theory]
    [InlineData("PresentFailed")]
    [InlineData("ResizeFailed")]
    public void ViewLostWithARecoverableReasonSendsViewAttachAgainWhileTheHostIsAlive(string reason)
    {
        var (channel, view) = AttachedView();

        channel.RaiseMessage(LostEnvelope(reason));

        var attaches = channel.Sent<ViewAttach>();
        Assert.Equal(2, attaches.Count);
        Assert.Equal(0x1234, attaches[1].ParentHwnd);
        Assert.True(view.IsAttached);
        Assert.Equal("attach=2;detach=0", view.StatusText);
    }

    [Fact]
    public void ViewLostDoesNotSendViewAttachAfterTheHostIsDestroyed()
    {
        var (channel, view) = AttachedView();
        view.OnHostDestroyed();

        channel.RaiseMessage(LostEnvelope("PresentFailed"));

        Assert.Single(channel.Sent<ViewAttach>());
        Assert.False(view.IsAttached);
    }

    [Fact]
    public void RepeatedViewLostStopsRetryingUntilViewReadyArrives()
    {
        var (channel, view) = AttachedView();

        for (var i = 0; i < SceneViewViewModel.MaxReattachAttempts + 3; i++)
        {
            channel.RaiseMessage(LostEnvelope("PresentFailed"));
        }
        Assert.Equal(1 + SceneViewViewModel.MaxReattachAttempts, channel.Sent<ViewAttach>().Count);
        Assert.False(view.IsAttached);

        // ViewReady を受けたら、また送り直せる。
        channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, ViewReady.MessageType, new ViewReady { Width = 800, Height = 600 }));
        view.OnHostReady(0x1234, 800, 600, 96);
        channel.RaiseMessage(LostEnvelope("PresentFailed"));
        Assert.Equal(2 + SceneViewViewModel.MaxReattachAttempts + 1, channel.Sent<ViewAttach>().Count);
    }

    // FR-SV-03（D-EDT-21）: ViewAttach のあと、最後に知ったカメラを SetViewCamera で送り直す。
    [Fact]
    public void AfterViewAttach_TheLastKnownCameraIsSentWithSetViewCamera()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var view = new SceneViewViewModel(new SelectionService(), channel);
        view.Attach(new RuntimeEventRouter(channel), new FakeEditorFocus(() => { }));
        // ヨー 90 度（+X を向く）。注視点 (1, 2, 3) から 10 m 後ろが位置。
        channel.RaiseMessage(ViewCameraStateTests.Event(new Vector3(1, 2, 3), ViewCameraStateTests.Yaw(90), distance: 10, speed: 7));

        view.OnHostReady(0x1234, 800, 600, 96);
        view.OnRuntimeReady();

        var camera = channel.LastSent<SetViewCamera>();
        var position = ViewCameraState.ReadVector3(camera.Position);
        Assert.NotNull(position);
        Assert.Equal(-9f, position.Value.X, 1e-4f);
        Assert.Equal(2f, position.Value.Y, 1e-4f);
        Assert.Equal(3f, position.Value.Z, 1e-4f);
        var rotation = ViewCameraState.ReadQuaternion(camera.Rotation);
        Assert.NotNull(rotation);
        Assert.Equal(ViewCameraStateTests.Yaw(90).Y, rotation.Value.Y, 1e-5f);
        Assert.Equal(7f, camera.Speed);
        Assert.Equal(10f, camera.Distance);
        Assert.Equal(SceneViewViewModel.SceneViewId, camera.ViewId);
        // ViewAttach が先（届いた順）。
        var types = channel.SentEnvelopes.Select(envelope => envelope.Type).ToList();
        Assert.True(types.IndexOf(ViewAttach.MessageType) < types.IndexOf(SetViewCamera.MessageType), string.Join(",", types));
    }

    [Fact]
    public void AfterViewAttach_NothingIsSentWhenNoCameraIsKnown()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var view = new SceneViewViewModel(new SelectionService(), channel);
        view.Attach(new RuntimeEventRouter(channel), new FakeEditorFocus(() => { }));

        view.OnHostReady(0x1234, 800, 600, 96);
        view.OnRuntimeReady();

        Assert.Single(channel.Sent<ViewAttach>());
        Assert.Empty(channel.Sent<SetViewCamera>());
    }

    [Fact]
    public void TheCameraIsSentAgainWhenTheRuntimeRestarts()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var view = new SceneViewViewModel(new SelectionService(), channel);
        view.Attach(new RuntimeEventRouter(channel), new FakeEditorFocus(() => { }));
        view.OnHostReady(0x1234, 800, 600, 96);
        view.OnRuntimeReady();
        channel.RaiseMessage(ViewCameraStateTests.Event(new Vector3(0, 0, 0), ViewCameraStateTests.Yaw(30), distance: 5, speed: 5));

        // 落ちて起動し直した（新しい RuntimeReady で ViewAttach を送り直す）。
        channel.RaiseDisconnected();
        channel.RaiseConnected();
        view.OnRuntimeReady();

        Assert.Equal(2, channel.Sent<ViewAttach>().Count);
        Assert.Single(channel.Sent<SetViewCamera>());
    }

    [Fact]
    public void TheSpeedChangedWhileStoppedIsSentAfterRestart()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var view = new SceneViewViewModel(new SelectionService(), channel);
        view.Attach(new RuntimeEventRouter(channel), new FakeEditorFocus(() => { }));
        view.OnHostReady(0x1234, 800, 600, 96);
        view.OnRuntimeReady();
        channel.RaiseMessage(ViewCameraStateTests.Event(Vector3.Zero, ViewCameraStateTests.Yaw(30), distance: 5, speed: 5));

        channel.RaiseDisconnected();
        view.Options.CameraSpeed = 42f;
        channel.RaiseConnected();
        view.OnRuntimeReady();

        Assert.Equal(2, channel.Sent<ViewAttach>().Count);
        Assert.Equal(42f, channel.LastSent<SetViewCamera>().Speed);
    }

    [Fact]
    public void StatusTextGetsYawAndPitchOnceACameraIsKnown()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var view = new SceneViewViewModel(new SelectionService(), channel);
        view.Attach(new RuntimeEventRouter(channel), new FakeEditorFocus(() => { }));
        var changed = new List<string?>();
        view.PropertyChanged += (_, e) => changed.Add(e.PropertyName);
        Assert.Equal("attach=0;detach=0", view.StatusText);

        // ヨー 12.5 度、ピッチ 0。
        channel.RaiseMessage(ViewCameraStateTests.Event(Vector3.Zero, ViewCameraStateTests.Yaw(12.5f), distance: 10, speed: 5));

        Assert.Equal("attach=0;detach=0;yaw=12.5;pitch=0.0", view.StatusText);
        Assert.Contains(nameof(SceneViewViewModel.StatusText), changed);
    }

    private static (FakeRuntimeChannel Channel, SceneViewViewModel View) AttachedView()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var router = new RuntimeEventRouter(channel);
        var view = new SceneViewViewModel(new SelectionService(), channel);
        view.Attach(router, new FakeEditorFocus(() => { }));
        view.OnHostReady(0x1234, 800, 600, 96);
        view.OnRuntimeReady();
        return (channel, view);
    }

    private static Envelope LostEnvelope(string reason)
    {
        return Envelope.Create(EnvelopeKind.Event, ViewLost.MessageType, new ViewLost { Reason = reason });
    }
}
