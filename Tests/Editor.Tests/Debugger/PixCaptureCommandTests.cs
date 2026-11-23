using SDEngine.Editor.Core.Debugger;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Debugger;

// FR-DBG-08: Capture (PIX) のボタンのコマンド。PIX が無くても動く（ランタイムの PixStatus / PixCaptured は偽の窓口から渡す）。
public class PixCaptureCommandTests
{
    private static (RenderingDebuggerToolbarViewModel Toolbar, FakeRuntimeChannel Channel) Create(bool pixAvailable, bool connected = true)
    {
        var channel = new FakeRuntimeChannel(connected);
        var router = new RuntimeEventRouter(channel);
        var toolbar = new RenderingDebuggerToolbarViewModel(channel);
        toolbar.Attach(router);
        channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, PixStatus.MessageType, new PixStatus { Available = pixAvailable }));
        return (toolbar, channel);
    }

    [Fact]
    public void Capture_button_requests_a_capture_and_sends_one_message()
    {
        var (toolbar, channel) = Create(pixAvailable: true);

        toolbar.CapturePixCommand.Execute(null);

        Assert.True(toolbar.IsCaptureRequested);
        Assert.Single(channel.SentEnvelopes);
        Assert.Single(channel.Sent<CapturePix>());
        Assert.Equal(EnvelopeKind.Command, channel.SentEnvelopes[0].Kind);
    }

    [Fact]
    public void Capture_button_is_disabled_when_pix_is_unavailable()
    {
        var (toolbar, channel) = Create(pixAvailable: false);

        Assert.False(toolbar.CapturePixCommand.CanExecute(null));
        toolbar.CapturePixCommand.Execute(null);
        Assert.False(toolbar.IsCaptureRequested);
        Assert.Empty(channel.SentEnvelopes);
    }

    [Fact]
    public void Capture_button_is_disabled_until_the_runtime_reports_pix_status()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var toolbar = new RenderingDebuggerToolbarViewModel(channel);
        toolbar.Attach(new RuntimeEventRouter(channel));

        Assert.False(toolbar.CapturePixCommand.CanExecute(null));
    }

    [Fact]
    public void Capture_button_is_disabled_while_a_capture_is_waiting_and_comes_back_after_PixCaptured()
    {
        var (toolbar, channel) = Create(pixAvailable: true);
        Assert.True(toolbar.CapturePixCommand.CanExecute(null));
        toolbar.CapturePixCommand.Execute(null);
        Assert.False(toolbar.CapturePixCommand.CanExecute(null));

        channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, PixCaptured.MessageType,
            new PixCaptured { Ok = true, Path = "C:/Work/SDEngine/Build/Captures/20261123-153000.wpix" }));

        Assert.False(toolbar.IsCaptureRequested);
        Assert.Equal("C:/Work/SDEngine/Build/Captures/20261123-153000.wpix", toolbar.LastCapturePath);
        Assert.Equal("", toolbar.LastCaptureError);
        Assert.True(toolbar.CapturePixCommand.CanExecute(null));
    }

    [Fact]
    public void A_failed_capture_clears_the_requested_state_and_keeps_the_reason()
    {
        var (toolbar, channel) = Create(pixAvailable: true);
        toolbar.CapturePixCommand.Execute(null);

        channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, PixCaptured.MessageType,
            new PixCaptured { Ok = false, Error = "PIX のキャプチャは使えない" }));

        Assert.False(toolbar.IsCaptureRequested);
        Assert.Equal("PIX のキャプチャは使えない", toolbar.LastCaptureError);
        Assert.Equal("", toolbar.LastCapturePath);
    }

    [Fact]
    public void Capture_button_is_disabled_when_the_runtime_is_not_connected()
    {
        var (toolbar, channel) = Create(pixAvailable: true);
        channel.RaiseDisconnected();

        Assert.False(toolbar.CapturePixCommand.CanExecute(null));
        Assert.False(toolbar.IsPixAvailable);
    }

    [Fact]
    public void The_rendering_debugger_owns_the_toolbar_and_routes_pix_events_to_it()
    {
        var fixture = DebuggerFixture.Create();
        fixture.Channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, PixStatus.MessageType, new PixStatus { Available = true }));

        Assert.True(fixture.Debugger.Toolbar.CapturePixCommand.CanExecute(null));
    }
}
