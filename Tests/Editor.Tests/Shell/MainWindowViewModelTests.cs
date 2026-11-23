using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Shell;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Shell;

public sealed class MainWindowViewModelTests
{
    [Fact]
    public void ToolbarAndToolsShareOneToolState()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var window = new MainWindowViewModel(channel, new FakeShellCommands(), new FakePlaybackControls(), FakeShellCommands.SamplePanels);
        Assert.Same(window.Tools, window.Toolbar.Tools);
        window.Tools.SelectTool(TransformTool.Scale);
        Assert.Equal(GizmoTool.Scale, channel.LastSent<SetTool>().Tool);
        Assert.Equal(7, window.Menu.Items.Count);
        Assert.Equal("Runtime: Stopped", window.StatusBar.ConnectionText);
    }
}
