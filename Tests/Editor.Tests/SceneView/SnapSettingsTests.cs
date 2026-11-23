using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.SceneView;

// FR-PLC-04: グリッドスナップの刻み（Q-PLC-02）。刻みは SceneViewOptions を通して、今の値をすべて載せた SetViewOptions で送る。
public sealed class SnapSettingsTests
{
    [Fact]
    public void Default_steps_are_the_Q_PLC_02_values_and_changes_are_sent_to_the_runtime()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var snap = new SnapSettingsViewModel(new SceneViewOptions(channel));

        Assert.Equal((0.25f, 15f, 0.1f), (snap.MoveStep, snap.RotateStep, snap.ScaleStep));
        snap.MoveStep = 0.5f;

        var sent = channel.LastSent<SetViewOptions>();
        Assert.Equal(0.5f, sent.Snap.Move);
        // ほかの値も一緒に載る（全部送り）。
        Assert.Equal(15f, sent.Snap.Rotate);
        Assert.Equal(0.1f, sent.Snap.Scale);
        Assert.Equal(SceneViewOptions.DefaultCameraSpeed, sent.CameraSpeed);
    }

    [Fact]
    public void Rotate_and_scale_steps_are_sent_with_the_other_steps()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var snap = new SnapSettingsViewModel(new SceneViewOptions(channel));

        snap.RotateStep = 45f;
        snap.ScaleStep = 0.5f;

        var sent = channel.LastSent<SetViewOptions>();
        Assert.Equal((0.25f, 45f, 0.5f), (sent.Snap.Move, sent.Snap.Rotate, sent.Snap.Scale));
    }

    [Fact]
    public void The_first_message_after_connecting_carries_the_steps()
    {
        var channel = new FakeRuntimeChannel(connected: false);
        var snap = new SnapSettingsViewModel(new SceneViewOptions(channel));
        snap.MoveStep = 2f;
        Assert.Empty(channel.Sent<SetViewOptions>());

        channel.RaiseConnected();

        Assert.Equal(2f, channel.LastSent<SetViewOptions>().Snap.Move);
    }

    [Fact]
    public void A_step_that_is_not_positive_or_not_a_number_is_refused()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var snap = new SnapSettingsViewModel(new SceneViewOptions(channel));
        var changed = new List<string?>();
        snap.PropertyChanged += (_, e) => changed.Add(e.PropertyName);

        snap.MoveStep = 0f;
        snap.RotateStep = -15f;
        snap.ScaleStep = float.NaN;

        Assert.Equal((0.25f, 15f, 0.1f), (snap.MoveStep, snap.RotateStep, snap.ScaleStep));
        Assert.Empty(channel.Sent<SetViewOptions>());
        // 数値欄の表示を、今の値に戻させる。
        Assert.Contains(nameof(SnapSettingsViewModel.MoveStep), changed);
        Assert.Contains(nameof(SnapSettingsViewModel.RotateStep), changed);
        Assert.Contains(nameof(SnapSettingsViewModel.ScaleStep), changed);
    }

    [Fact]
    public void Steps_start_from_the_defaults_every_time()
    {
        var first = new SnapSettingsViewModel(new SceneViewOptions(new FakeRuntimeChannel(connected: true)));
        first.MoveStep = 4f;

        var second = new SnapSettingsViewModel(new SceneViewOptions(new FakeRuntimeChannel(connected: true)));

        Assert.Equal(0.25f, second.MoveStep);
    }

    [Fact]
    public void The_toolbar_button_shows_the_move_step_and_follows_changes()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var view = new SceneViewViewModel(new SelectionService(), channel);
        var changed = new List<string?>();
        view.Toolbar.PropertyChanged += (_, e) => changed.Add(e.PropertyName);
        Assert.Equal("Snap 0.25", view.Toolbar.SnapButtonText);

        view.Toolbar.Snap.MoveStep = 0.5f;

        Assert.Equal("Snap 0.5", view.Toolbar.SnapButtonText);
        Assert.Contains(nameof(SceneViewToolbarViewModel.SnapButtonText), changed);
    }
}
