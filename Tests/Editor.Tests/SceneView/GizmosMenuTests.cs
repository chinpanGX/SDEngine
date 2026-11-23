using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.SceneView;

// FR-SV-06: Gizmos メニュー（Grid、Icons、Volume）の切り替え。送るのは SceneViewOptions だけで、いつも今の値をすべて載せる。
public sealed class GizmosMenuTests
{
    private static (FakeRuntimeChannel Channel, SceneViewViewModel View) Build(bool connected = true)
    {
        var channel = new FakeRuntimeChannel(connected);
        var view = new SceneViewViewModel(new SelectionService(), channel);
        view.Attach(new RuntimeEventRouter(channel), new FakeEditorFocus(() => { }));
        return (channel, view);
    }

    [Fact]
    public void GridIconsAndVolumeAreOnByDefault()
    {
        var (_, view) = Build();

        Assert.True(view.Toolbar.ShowGrid);
        Assert.True(view.Toolbar.ShowIcons);
        Assert.True(view.Toolbar.ShowVolume);
    }

    [Fact]
    public void ToggleVolumeSendsSetViewOptionsWithTheNewValue()
    {
        var (channel, view) = Build();

        view.Toolbar.ToggleVolumeCommand.Execute(null);

        Assert.False(view.Toolbar.ShowVolume);
        var sent = channel.LastSent<SetViewOptions>();
        Assert.False(sent.Gizmos.Volume);
        Assert.True(sent.Gizmos.Grid);
        Assert.True(sent.Gizmos.Icons);
    }

    [Fact]
    public void ToggleGridSendsSetViewOptionsWithTheNewValue()
    {
        var (channel, view) = Build();

        view.Toolbar.ToggleGridCommand.Execute(null);

        Assert.False(view.Toolbar.ShowGrid);
        Assert.False(channel.LastSent<SetViewOptions>().Gizmos.Grid);
    }

    [Fact]
    public void ToggleIconsKeepsTheGridAndTheCameraSpeed()
    {
        var (channel, view) = Build();
        view.Toolbar.CameraSpeed = 3;

        view.Toolbar.ToggleIconsCommand.Execute(null);

        var sent = channel.LastSent<SetViewOptions>();
        Assert.False(sent.Gizmos.Icons);
        Assert.True(sent.Gizmos.Grid);
        Assert.Equal(3f, sent.CameraSpeed);
    }

    [Fact]
    public void ValuesAreSentAgainAfterReconnecting()
    {
        var (channel, view) = Build(connected: false);

        view.Toolbar.ToggleGridCommand.Execute(null);
        Assert.Empty(channel.Sent<SetViewOptions>());

        channel.RaiseConnected();

        var sent = Assert.Single(channel.Sent<SetViewOptions>());
        Assert.False(sent.Gizmos.Grid);
        Assert.Equal(view.Toolbar.ShowGrid, sent.Gizmos.Grid);
    }

    [Fact]
    public void TogglingSetsCheckBoxStateAndRaisesPropertyChanged()
    {
        var (_, view) = Build();
        var changed = new List<string?>();
        view.Toolbar.PropertyChanged += (_, e) => changed.Add(e.PropertyName);

        view.Toolbar.ToggleIconsCommand.Execute(null);

        Assert.Contains(nameof(SceneViewToolbarViewModel.ShowIcons), changed);
    }

    [Fact]
    public void TogglingDoesNotPushAnUndoEntry()
    {
        var (channel, view) = Build();

        view.Toolbar.ToggleGridCommand.Execute(null);

        // 表示の切り替えはドキュメントの編集ではない（D-EDT-10）。送るのは SetViewOptions だけ。
        Assert.Single(channel.Sent<SetViewOptions>());
        Assert.Single(channel.SentEnvelopes);
    }
}
