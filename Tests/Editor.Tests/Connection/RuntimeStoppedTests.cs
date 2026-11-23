using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Connection;

// ランタイムが止まったときの継続と再起動（FR-EDT-15。S-15、U-12、X-15、X-16）。偽のランタイムと偽の時計で確かめる。
public sealed class RuntimeStoppedTests
{
    private readonly TestTimeProvider _time = new();
    private readonly FakeRuntime _runtime = new();

    private RuntimeConnectionManager CreateManager() => new(_runtime.Launcher, _runtime.Endpoint, _time);

    private void Connect(RuntimeConnectionManager manager)
    {
        manager.Start();
        _runtime.SendHello(matchingHashes: true);
        _runtime.SendRuntimeReady();
        _runtime.CompleteInitialSync();
        Assert.Equal(ConnectionState.Connected, manager.State);
    }

    [Fact]
    public void Disconnect_ShowsStoppedWithExitCode_AndDoesNotRestartAutomatically()
    {
        using var manager = CreateManager();
        var stopped = new RuntimeStoppedViewModel(manager);
        var disconnected = 0;
        manager.Disconnected += () => disconnected++;
        Connect(manager);
        Assert.False(stopped.IsVisible);

        _runtime.Launcher.Process!.Exit(-1073741819);
        _time.Advance(TimeSpan.FromMinutes(10));

        Assert.Equal(ConnectionState.Stopped, manager.State);
        Assert.True(stopped.IsStopped);
        Assert.Equal("Runtime stopped", stopped.Title);
        Assert.Equal("Exit code: -1073741819", stopped.ExitCodeText);
        Assert.Equal(-1073741819, manager.ExitCode);
        Assert.Equal(1, disconnected);
        // 自動では起動し直さない（X-15）。
        Assert.Single(_runtime.Launcher.Requests);
        Assert.True(stopped.RestartCommand.CanExecute(null));
    }

    [Fact]
    public void ConnectionLoss_KillsTheProcess_AndShowsItsExitCode()
    {
        using var manager = CreateManager();
        var stopped = new RuntimeStoppedViewModel(manager);
        Connect(manager);

        _runtime.Endpoint.RaiseDisconnected();

        Assert.True(_runtime.Launcher.Process!.WasKilled);
        Assert.Equal("Runtime connection lost.", manager.StopReason);
        Assert.Equal("Exit code: -1", stopped.ExitCodeText);
    }

    [Fact]
    public void RestartCommand_LaunchesAgainOnTheSamePort_AndConnectsAgain()
    {
        using var manager = CreateManager();
        var states = new List<ConnectionState>();
        Connect(manager);
        var first = _runtime.Launcher.Process!;
        first.Exit(1);
        manager.StateChanged += states.Add;
        Assert.True(manager.RestartCommand.CanExecute(null));

        manager.RestartCommand.Execute(null);

        Assert.Equal(ConnectionState.Connecting, manager.State);
        Assert.Equal(2, _runtime.Launcher.Requests.Count);
        Assert.Equal(_runtime.Launcher.Requests[0].Port, _runtime.Launcher.Requests[1].Port);
        Assert.Equal(_runtime.Launcher.Requests[0].Session, _runtime.Launcher.Requests[1].Session);
        Assert.NotSame(first, _runtime.Launcher.Process);
        Assert.Null(manager.ExitCode);
        Assert.False(manager.RestartCommand.CanExecute(null));
        _runtime.SendHello(matchingHashes: true);
        _runtime.SendRuntimeReady();
        Assert.Equal([ConnectionState.Connecting, ConnectionState.Connected], states);
    }

    [Fact]
    public void RestartCommand_IsDisabled_WhileConnectedOrConnecting()
    {
        using var manager = CreateManager();
        Assert.False(manager.RestartCommand.CanExecute(null));
        manager.Start();
        Assert.False(manager.RestartCommand.CanExecute(null));
        _runtime.SendHello(matchingHashes: true);
        _runtime.SendRuntimeReady();
        Assert.False(manager.RestartCommand.CanExecute(null));
        manager.RestartCommand.Execute(null);
        Assert.Single(_runtime.Launcher.Requests);
    }

    [Fact]
    public void StaleConnectionEnd_AfterRestart_DoesNotStopTheNewRuntime()
    {
        using var manager = CreateManager();
        Connect(manager);
        _runtime.Launcher.Process!.Exit(1);
        manager.RestartCommand.Execute(null);

        // 前のランタイムの接続の終わりが、再起動のあとに届いた。
        _runtime.Endpoint.RaiseDisconnected();

        Assert.Equal(ConnectionState.Connecting, manager.State);
    }

    [Fact]
    public void ForceRestart_KillsTheHungRuntime_AndStartsANewOne()
    {
        using var manager = CreateManager();
        Connect(manager);
        var hung = _runtime.Launcher.Process!;

        manager.ForceRestart();

        Assert.True(hung.WasKilled);
        Assert.Equal(2, _runtime.Launcher.Requests.Count);
        Assert.Equal(ConnectionState.Connecting, manager.State);
    }

    [Fact]
    public void HangState_ShowsWaitAndForceQuitChoices_AndNeverActsAlone()
    {
        using var manager = CreateManager();
        Connect(manager);
        var hang = new HangDetector(_time, () => manager.Process, new FakeDebuggerProbe(attached: false));
        var stopped = new RuntimeStoppedViewModel(manager, hang);
        hang.OnHeartbeat(frameIndex: 1);

        _time.Advance(TimeSpan.FromSeconds(4));

        Assert.True(stopped.IsHung);
        Assert.Equal("Runtime not responding", stopped.Title);
        Assert.False(_runtime.Launcher.Process!.WasKilled);
        Assert.Equal(ConnectionState.Connected, manager.State);

        stopped.WaitCommand.Execute(null);
        Assert.False(stopped.IsHung);

        _time.Advance(TimeSpan.FromSeconds(4));
        Assert.True(stopped.IsHung);
        stopped.ForceRestartCommand.Execute(null);
        Assert.Equal(2, _runtime.Launcher.Requests.Count);
    }

    [Fact]
    public void RuntimeRequiredCommands_AreDisabledWhileStopped_ButEditAndSaveAreNot()
    {
        using var manager = CreateManager();
        using var guard = new RuntimeRequiredGuard(manager);
        var placed = 0;
        var edited = 0;
        var notices = new List<string>();
        guard.NoticeRaised += notices.Add;
        var place = guard.CreateCommand(() => placed++);
        // データの編集と保存と Undo は、ガードを通さない（U-12）。
        var edit = new CommunityToolkit.Mvvm.Input.RelayCommand(() => edited++);

        Assert.False(place.CanExecute(null));
        place.Execute(null);
        edit.Execute(null);
        Assert.Equal(0, placed);
        Assert.Equal(1, edited);
        Assert.Equal(["ランタイムを起動してください"], notices);

        Connect(manager);
        Assert.True(place.CanExecute(null));
        place.Execute(null);
        Assert.Equal(1, placed);

        _runtime.Launcher.Process!.Exit(1);
        Assert.False(place.CanExecute(null));
    }

    [Fact]
    public void HandshakeRejected_ShowsTheRebuildMessageInTheStoppedView()
    {
        using var manager = CreateManager();
        var stopped = new RuntimeStoppedViewModel(manager);
        manager.Start();

        _runtime.SendHello(matchingHashes: false);

        Assert.True(stopped.IsStopped);
        Assert.Equal("Runtime stopped", stopped.Title);
        Assert.Equal("Runtime version mismatch. Rebuild Runtime.", stopped.Detail);
    }
}
