using SDEngine.Editor.Core.Playback;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Shell;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Shell;

// 受け入れ条件 1（FR-EDT-05）
public sealed class ToolbarViewModelTests
{
    [Theory]
    [InlineData(TransformTool.Hand)]
    [InlineData(TransformTool.Move)]
    [InlineData(TransformTool.Rotate)]
    [InlineData(TransformTool.Scale)]
    public void ToolButtonChangesToolAndSendsSetTool(TransformTool tool)
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var toolbar = new ToolbarViewModel(new ToolState(channel), new FakePlaybackControls());
        // 既定の Move を選び直しても変化は無いので、いったん別のツールにしてから選ぶ。
        toolbar.SelectToolCommand.Execute(tool == TransformTool.Hand ? TransformTool.Scale : TransformTool.Hand);
        toolbar.SelectToolCommand.Execute(tool);
        Assert.Equal(tool, toolbar.Tools.Current);
        Assert.Equal(tool.ToString(), channel.LastSent<SetTool>().Tool.ToString());
    }

    [Fact]
    public void PivotAndSpaceButtonsChangeStateAndSendSetTool()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var toolbar = new ToolbarViewModel(new ToolState(channel), new FakePlaybackControls());
        toolbar.SelectPivotCommand.Execute(PivotMode.Center);
        toolbar.SelectSpaceCommand.Execute(ToolSpace.Local);
        Assert.Equal(PivotMode.Center, toolbar.Tools.Pivot);
        Assert.Equal(ToolSpace.Local, toolbar.Tools.Space);
        var last = channel.LastSent<SetTool>();
        Assert.Equal(GizmoPivot.Center, last.Pivot);
        Assert.Equal(GizmoSpace.Local, last.Space);
        Assert.Equal(GizmoTool.Move, last.Tool);
    }

    [Fact]
    public void ToolChangeWhileStoppedIsNotSentButIsSentAgainOnConnect()
    {
        var channel = new FakeRuntimeChannel(connected: false);
        var tools = new ToolState(channel);
        tools.SelectTool(TransformTool.Rotate);
        Assert.Empty(channel.Sent<SetTool>());
        channel.RaiseConnected();
        Assert.Equal(GizmoTool.Rotate, channel.LastSent<SetTool>().Tool);
    }

    [Fact]
    public void SelectingTheSameToolAgainSendsNothing()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var tools = new ToolState(channel);
        tools.SelectTool(TransformTool.Move);
        Assert.Empty(channel.Sent<SetTool>());
    }

    [Fact]
    public void PlayPauseStepButtonsCallThePlaybackControls()
    {
        var playback = new FakePlaybackControls();
        var toolbar = new ToolbarViewModel(new ToolState(new FakeRuntimeChannel()), playback);
        toolbar.Playback.PlayCommand.Execute(null);
        toolbar.Playback.PauseCommand.Execute(null);
        toolbar.Playback.StepCommand.Execute(null);
        Assert.Equal(["Play", "Pause", "Step"], playback.Calls);
    }

    [Fact]
    public void RealPlaybackViewModelIsConnectedToTheToolbarButtons()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var playback = new PlaybackViewModel(channel);
        var toolbar = new ToolbarViewModel(new ToolState(channel), playback);
        Assert.False(toolbar.Playback.StepCommand.CanExecute(null));
        toolbar.Playback.PlayCommand.Execute(null);
        Assert.Equal("playing", channel.LastSent<SetPlayState>().State);
        playback.OnPlayStateChanged("paused");
        toolbar.Playback.StepCommand.Execute(null);
        Assert.True(channel.LastSent<SetPlayState>().StepFrame);
    }

    [Fact]
    public void TimeScaleFieldIsConnectedToThePlaybackViewModel()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var playback = new PlaybackViewModel(channel);
        var toolbar = new ToolbarViewModel(new ToolState(channel), playback);
        Assert.Equal(1.0, toolbar.Playback.TimeScale);
        toolbar.Playback.TimeScale = 9.0;
        Assert.Equal(4.0, toolbar.Playback.TimeScale);
        Assert.Equal(4.0f, channel.LastSent<SetTimeScale>().TimeScale);
    }

    [Fact]
    public void UnavailablePlaybackControlsCannotExecuteAndTimeScaleIsOne()
    {
        var playback = new UnavailablePlaybackControls();
        Assert.False(playback.PlayCommand.CanExecute(null));
        Assert.False(playback.PauseCommand.CanExecute(null));
        Assert.False(playback.StepCommand.CanExecute(null));
        Assert.Equal(1.0, playback.TimeScale);
    }
}
