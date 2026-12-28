using System.Text.Json.Nodes;
using SDEngine.Editor.Core.GameView;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.GameView;

/// <summary>Game View のパネル。ツールバーの選択肢、ランタイムへ送るメッセージ、Aspect と Res の枠。</summary>
public sealed class GameViewViewModelTests
{
    private const long HostHandle = 0x1234;

    /// <summary>入れ物、パネルの大きさ、RuntimeReady をそろえて、<c>ViewAttach</c> を送った状態にする。</summary>
    private static GameViewViewModel CreateAttached(FakeRuntimeChannel channel, double width = 800, double height = 600)
    {
        var viewModel = new GameViewViewModel(channel);
        viewModel.OnHostReady(HostHandle, 1, 1, 96);
        viewModel.OnPanelSizeChanged(width, height);
        channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, RuntimeReady.MessageType, new RuntimeReady()));
        return viewModel;
    }

    [Fact]
    public void Toolbar_choices_follow_the_unity_defaults_and_the_camera_is_read_only()
    {
        var viewModel = new GameViewViewModel(new FakeRuntimeChannel());
        string[] aspects = ["Free Aspect", "16:9", "16:10", "4:3"];
        string[] resolutions = ["Panel", "1920x1080", "1280x720"];
        Assert.Equal(aspects, viewModel.AspectChoices);
        Assert.Equal(resolutions, viewModel.ResolutionChoices);   // 先頭は Panel（決めたこと 4）
        Assert.Equal("Free Aspect", viewModel.SelectedAspect);
        Assert.Equal("Panel", viewModel.SelectedResolution);
        Assert.False(viewModel.ShowStats);
        Assert.False(viewModel.IsCameraSelectable);
    }

    [Fact]
    public void Attach_sends_the_game_view_id_and_kind_with_the_whole_panel_by_default()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var viewModel = CreateAttached(channel);

        var attach = Assert.Single(channel.Sent<ViewAttach>());
        Assert.Equal(GameViewViewModel.GameViewId, attach.ViewId);
        Assert.Equal(1, attach.ViewId);
        Assert.Equal("game", attach.Kind);
        Assert.Equal(HostHandle, attach.ParentHwnd);
        Assert.Equal(800, attach.Width);
        Assert.Equal(600, attach.Height);
        Assert.Equal("attach=1;detach=0", viewModel.StatusText);

        // 今の選択も送る（ランタイムを起動し直しても、選択が既定に戻らないため）。
        var options = Assert.Single(channel.Sent<SetViewOptions>());
        Assert.Equal(1, options.ViewId);
        Assert.False(options.ShowStats);
        Assert.Equal("free", options.Aspect);
        Assert.Equal(0, options.Resolution.Width);
        Assert.Equal(0, options.Resolution.Height);
    }

    [Fact]
    public void Nothing_is_sent_before_the_host_the_panel_size_and_the_runtime_are_all_ready()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var viewModel = new GameViewViewModel(channel);
        viewModel.OnHostReady(HostHandle, 1, 1, 96);
        channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, RuntimeReady.MessageType, new RuntimeReady()));
        Assert.Empty(channel.SentEnvelopes);

        viewModel.OnPanelSizeChanged(640, 480);
        Assert.Single(channel.Sent<ViewAttach>());
    }

    [Fact]
    public void Toggling_stats_sends_SetViewOptions_for_the_game_view()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var viewModel = CreateAttached(channel);
        channel.Clear();

        viewModel.ShowStats = true;

        var options = Assert.Single(channel.Sent<SetViewOptions>());
        Assert.Equal(1, options.ViewId);
        Assert.True(options.ShowStats);

        viewModel.ShowStats = false;
        Assert.False(channel.LastSent<SetViewOptions>().ShowStats);
    }

    [Fact]
    public void Aspect_is_sent_to_the_runtime_and_the_host_stays_the_whole_panel()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var viewModel = CreateAttached(channel);
        channel.Clear();

        viewModel.SelectedAspect = "16:9";

        // 枠と余白はランタイムが決める（ComputeGameViewLayout）。入れ物はパネル全体のままで、大きさは送り直さない。
        Assert.Equal("16:9", channel.LastSent<SetViewOptions>().Aspect);
        Assert.Equal(800, viewModel.HostWidth);
        Assert.Equal(600, viewModel.HostHeight);
        Assert.False(viewModel.FlushPendingResize());
        Assert.Empty(channel.Sent<ViewResize>());

        viewModel.OnPanelSizeChanged(1000, 600);

        Assert.True(viewModel.FlushPendingResize());
        var resize = Assert.Single(channel.Sent<ViewResize>());
        Assert.Equal(1, resize.ViewId);
        Assert.Equal(1000, resize.Width);
        Assert.Equal(600, resize.Height);
        // 同じ大きさは送り直さない。
        Assert.False(viewModel.FlushPendingResize());
    }

    [Fact]
    public void Fixed_resolution_disables_the_aspect_and_is_sent_to_the_runtime()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var viewModel = CreateAttached(channel);
        Assert.True(viewModel.IsAspectEnabled);

        viewModel.SelectedResolution = "1280x720";

        Assert.False(viewModel.IsAspectEnabled);
        var options = channel.LastSent<SetViewOptions>();
        Assert.Equal(1280, options.Resolution.Width);
        Assert.Equal(720, options.Resolution.Height);
        // 入れ物はパネル全体のまま。縮めて出す範囲はランタイムが決める（規則のテストは GameViewLayoutTests.cpp）。
        Assert.Equal(800, viewModel.HostWidth);
        Assert.Equal(600, viewModel.HostHeight);
    }

    [Fact]
    public void Frame_is_the_panel_in_physical_pixels_and_the_host_size_is_in_dip()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var viewModel = new GameViewViewModel(channel) { SelectedResolution = "1280x720" };
        viewModel.OnHostReady(HostHandle, 1, 1, 192);
        viewModel.OnPanelSizeChanged(800, 600);   // 200% なので 1600x1200 ピクセル
        channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, RuntimeReady.MessageType, new RuntimeReady()));

        var attach = Assert.Single(channel.Sent<ViewAttach>());
        Assert.Equal(1600, attach.Width);
        Assert.Equal(1200, attach.Height);
        Assert.Equal(192, attach.Dpi);
        Assert.Equal(800, viewModel.HostWidth);
        Assert.Equal(600, viewModel.HostHeight);
    }

    private static void SendScreenSize(FakeRuntimeChannel channel, int width, int height)
    {
        channel.RaiseMessage(Envelope.Create(
            EnvelopeKind.Event, GameViewState.MessageType,
            new GameViewState { ViewId = 1, MainCameraName = "Main Camera", ScreenWidth = width, ScreenHeight = height }));
    }

    [Fact]
    public void Ui_screen_size_is_1920x1080_before_the_first_state()
    {
        var viewModel = new GameViewViewModel(new FakeRuntimeChannel(connected: true));

        Assert.Equal(new System.Numerics.Vector2(1920, 1080), GameViewViewModel.DefaultUiScreenSize);
        Assert.Equal(new System.Numerics.Vector2(1920, 1080), viewModel.UiScreenSize);
    }

    [Fact]
    public void Ui_screen_size_follows_the_state_and_ignores_empty_sizes()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var viewModel = new GameViewViewModel(channel);

        SendScreenSize(channel, 1280, 720);
        Assert.Equal(new System.Numerics.Vector2(1280, 720), viewModel.UiScreenSize);

        SendScreenSize(channel, 0, 720);
        Assert.Equal(new System.Numerics.Vector2(1280, 720), viewModel.UiScreenSize);

        SendScreenSize(channel, 1280, -1);
        Assert.Equal(new System.Numerics.Vector2(1280, 720), viewModel.UiScreenSize);

        SendScreenSize(channel, 800, 450);
        Assert.Equal(new System.Numerics.Vector2(800, 450), viewModel.UiScreenSize);
        Assert.Equal("Main Camera", viewModel.CameraText);
    }

    [Fact]
    public void Ui_screen_size_is_kept_after_disconnect()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var viewModel = new GameViewViewModel(channel);
        SendScreenSize(channel, 1280, 720);

        channel.RaiseDisconnected();

        Assert.Equal(new System.Numerics.Vector2(1280, 720), viewModel.UiScreenSize);
    }

    [Fact]
    public void Camera_field_shows_the_main_camera_name_or_none()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var viewModel = new GameViewViewModel(channel);
        Assert.Equal("なし", viewModel.CameraText);

        channel.RaiseMessage(Envelope.Create(
            EnvelopeKind.Event, GameViewState.MessageType, new GameViewState { ViewId = 1, MainCameraName = "Main Camera" }));
        Assert.Equal("Main Camera", viewModel.CameraText);

        channel.RaiseMessage(Envelope.Create(
            EnvelopeKind.Event, GameViewState.MessageType, new GameViewState { ViewId = 1, MainCameraName = "" }));
        Assert.Equal("なし", viewModel.CameraText);
    }

    [Fact]
    public void Destroying_the_host_sends_ViewDetach_and_a_new_host_attaches_again()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var viewModel = CreateAttached(channel);

        viewModel.OnHostDestroyed();
        Assert.Equal(1, Assert.Single(channel.Sent<ViewDetach>()).ViewId);

        viewModel.OnHostReady(0x5678, 1, 1, 96);
        Assert.Equal(2, channel.Sent<ViewAttach>().Count);
        Assert.Equal(0x5678, channel.LastSent<ViewAttach>().ParentHwnd);
        Assert.Equal("attach=2;detach=1", viewModel.StatusText);
    }

    [Fact]
    public void Selection_is_kept_in_the_settings_file()
    {
        var file = Path.Combine(Path.GetTempPath(), $"sdengine-gameview-{Guid.NewGuid():N}", "GameView.json");
        try
        {
            var first = new GameViewViewModel(new FakeRuntimeChannel(), file)
            {
                SelectedAspect = "4:3",
                SelectedResolution = "1920x1080",
                ShowStats = true,
            };
            Assert.True(File.Exists(file));

            var second = new GameViewViewModel(new FakeRuntimeChannel(), file);
            Assert.Equal(first.SelectedAspect, second.SelectedAspect);
            Assert.Equal("4:3", second.SelectedAspect);
            Assert.Equal("1920x1080", second.SelectedResolution);
            Assert.True(second.ShowStats);
        }
        finally
        {
            var directory = Path.GetDirectoryName(file)!;
            if (Directory.Exists(directory))
            {
                Directory.Delete(directory, recursive: true);
            }
        }
    }

    [Fact]
    public void Broken_settings_file_falls_back_to_the_defaults()
    {
        var file = Path.Combine(Path.GetTempPath(), $"sdengine-gameview-{Guid.NewGuid():N}.json");
        try
        {
            File.WriteAllText(file, "{ \"Aspect\": \"21:9\", ");
            var viewModel = new GameViewViewModel(new FakeRuntimeChannel(), file);
            Assert.Equal("Free Aspect", viewModel.SelectedAspect);
            Assert.Equal("Panel", viewModel.SelectedResolution);
        }
        finally
        {
            File.Delete(file);
        }
    }

    private static void RaiseReady(FakeRuntimeChannel channel)
    {
        channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, RuntimeReady.MessageType, new RuntimeReady()));
    }

    [Fact]
    public void MuteAudio_SendsOneCommand_AndStaysAfterStop()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var viewModel = new GameViewViewModel(channel);
        Assert.False(viewModel.MuteAudio);
        // RuntimeReady の前は、送らない。
        viewModel.MuteAudio = true;
        viewModel.MuteAudio = false;
        Assert.Empty(channel.Sent<SetAudioMute>());

        RaiseReady(channel);
        Assert.Empty(channel.Sent<SetAudioMute>());
        viewModel.MuteAudio = true;
        // 再生と停止では、変わらない。
        foreach (var state in new[] { "Playing", "Stopped" })
        {
            channel.RaiseMessage(Envelope.Create(
                EnvelopeKind.Event, PlayStateChanged.MessageType, new JsonObject { ["state"] = state }));
        }

        Assert.True(Assert.Single(channel.Sent<SetAudioMute>()).Muted);
        Assert.True(viewModel.MuteAudio);
    }

    [Theory]
    [InlineData(true, 1)]
    [InlineData(false, 0)]
    public void MuteAudio_IsSentAgainOnTheNextRuntimeReady_OnlyWhenOn(bool muted, int expectedCount)
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var viewModel = new GameViewViewModel(channel);
        RaiseReady(channel);
        viewModel.MuteAudio = muted;
        channel.RaiseDisconnected();
        // つながっていないあいだは、送らない。
        viewModel.MuteAudio = !muted;
        viewModel.MuteAudio = muted;
        channel.Clear();

        channel.RaiseConnected();
        Assert.Empty(channel.Sent<SetAudioMute>());
        RaiseReady(channel);
        Assert.Equal(expectedCount, channel.Sent<SetAudioMute>().Count);
        Assert.All(channel.Sent<SetAudioMute>(), message => Assert.True(message.Muted));
    }

    [Fact]
    public void MuteAudio_IsSavedInTheSettingsFile()
    {
        var directory = Path.Combine(Path.GetTempPath(), $"sdengine-gameview-{Guid.NewGuid():N}");
        var file = Path.Combine(directory, "GameView.json");
        var oldFile = Path.Combine(directory, "Old.json");
        try
        {
            _ = new GameViewViewModel(new FakeRuntimeChannel(), file) { MuteAudio = true };
            Assert.True(new GameViewViewModel(new FakeRuntimeChannel(), file).MuteAudio);

            // Mute Audio を足す前の形。
            File.WriteAllText(oldFile, """{"Aspect":"4:3","Resolution":"1920x1080","ShowStats":true}""");
            var old = new GameViewViewModel(new FakeRuntimeChannel(), oldFile);
            Assert.False(old.MuteAudio);
            Assert.Equal("4:3", old.SelectedAspect);
            Assert.Equal("1920x1080", old.SelectedResolution);
            Assert.True(old.ShowStats);
        }
        finally
        {
            if (Directory.Exists(directory))
            {
                Directory.Delete(directory, recursive: true);
            }
        }
    }
}
