using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Connection;

// 受け入れ条件 1（FR-EDT-13）: 接続状態の ViewModel テスト（機械判定）。偽のランタイムと偽の時計で、状態の移り変わりとタイムアウトを確かめる。
public sealed class RuntimeConnectionManagerTests
{
    private static readonly TimeSpan s_connectTimeout = TimeSpan.FromSeconds(10);

    private readonly TestTimeProvider _time = new();
    private readonly FakeRuntime _runtime = new();

    private RuntimeConnectionManager CreateManager(RuntimeConnectionOptions? options = null) =>
        new(_runtime.Launcher, _runtime.Endpoint, _time, options);

    [Fact]
    public void State_GoesConnectingThenConnected_WhenHandshakeAndReadyArrive()
    {
        using var manager = CreateManager();
        var status = new ConnectionStatusViewModel(manager);
        var states = new List<ConnectionState>();
        manager.StateChanged += states.Add;

        Assert.Equal(ConnectionState.Stopped, manager.State);
        manager.Start();
        Assert.Equal("Runtime: Connecting", status.Text);
        _runtime.SendHello(matchingHashes: true);
        _runtime.SendRuntimeReady();
        _runtime.CompleteInitialSync();

        Assert.Equal("Runtime: Connected", status.Text);
        Assert.Equal([ConnectionState.Connecting, ConnectionState.Connected], states);
        Assert.Null(manager.StopReason);
    }

    [Fact]
    public void Start_ListensFirst_ThenLaunchesTheRuntimeWithPortSessionAndEditorPid()
    {
        using var manager = CreateManager(new RuntimeConnectionOptions { RuntimeArguments = ["--null-render"] });
        manager.Start();

        Assert.True(_runtime.Endpoint.IsStarted);
        var request = Assert.Single(_runtime.Launcher.Requests);
        Assert.Equal(_runtime.Endpoint.Port, request.Port);
        Assert.Equal(manager.Session, request.Session);
        Assert.Equal(Environment.ProcessId, request.EditorPid);
        Assert.Equal(["--null-render"], request.ExtraArguments);
    }

    [Fact]
    public void Session_Is128BitRandomHex_AndDiffersEachTime()
    {
        var first = RuntimeConnectionManager.NewSessionToken();
        var second = RuntimeConnectionManager.NewSessionToken();

        Assert.Matches("^[0-9a-f]{32}$", first);
        Assert.Matches("^[0-9a-f]{32}$", second);
        Assert.NotEqual(first, second);
        using var manager = CreateManager();
        Assert.Matches("^[0-9a-f]{32}$", manager.Session);
    }

    [Fact]
    public void State_BecomesStopped_WhenNoConnectionWithinTenSeconds()
    {
        using var manager = CreateManager();
        manager.Start();

        _time.Advance(s_connectTimeout - TimeSpan.FromMilliseconds(1));
        Assert.Equal(ConnectionState.Connecting, manager.State);
        _time.Advance(TimeSpan.FromMilliseconds(1));

        Assert.Equal(ConnectionState.Stopped, manager.State);
        Assert.Contains("10 seconds", manager.StopReason);
        Assert.True(_runtime.Launcher.Process!.WasKilled);
    }

    [Fact]
    public void ConnectTimeout_IsCancelled_WhenTheRuntimeConnects()
    {
        using var manager = CreateManager();
        manager.Start();
        _runtime.SendHello(matchingHashes: true);

        _time.Advance(s_connectTimeout + TimeSpan.FromSeconds(1));

        Assert.Equal(ConnectionState.Connecting, manager.State);
    }

    [Fact]
    public void InitTimeout_IsExtendedByInitProgress()
    {
        using var manager = CreateManager();
        manager.Start();
        _runtime.SendHello(matchingHashes: true);

        // 進捗が来るたびに、止まった判定の 15 秒が延びる。
        for (var i = 0; i < 5; i++)
        {
            _time.Advance(TimeSpan.FromSeconds(14));
            Assert.Equal(ConnectionState.Connecting, manager.State);
            _runtime.SendInitProgress();
        }
        // 進捗が 15 秒止まったら失敗。
        _time.Advance(TimeSpan.FromSeconds(14));
        Assert.Equal(ConnectionState.Connecting, manager.State);
        _time.Advance(TimeSpan.FromSeconds(1));

        Assert.Equal(ConnectionState.Stopped, manager.State);
        Assert.Contains("stalled", manager.StopReason);
    }

    [Fact]
    public void InitTimeout_TotalLimitIsOneHundredTwentySeconds_EvenWhenProgressKeepsComing()
    {
        using var manager = CreateManager();
        manager.Start();
        _runtime.SendHello(matchingHashes: true);

        for (var elapsed = 10; elapsed < 120; elapsed += 10)
        {
            _time.Advance(TimeSpan.FromSeconds(10));
            Assert.Equal(ConnectionState.Connecting, manager.State);
            _runtime.SendInitProgress();
        }
        _time.Advance(TimeSpan.FromSeconds(10));

        Assert.Equal(ConnectionState.Stopped, manager.State);
        Assert.Contains("120 seconds", manager.StopReason);
        Assert.True(_runtime.Launcher.Process!.WasKilled);
    }

    [Fact]
    public void Connected_StopsAllTimers()
    {
        using var manager = CreateManager();
        manager.Start();
        _runtime.SendHello(matchingHashes: true);
        _runtime.SendRuntimeReady();

        Assert.Equal(0, _time.ActiveTimerCount);
        _time.Advance(TimeSpan.FromMinutes(10));
        Assert.Equal(ConnectionState.Connected, manager.State);
    }

    [Fact]
    public void HandshakeRejected_MakesTheStateStopped_WithTheReason()
    {
        using var manager = CreateManager();
        manager.Start();

        _runtime.SendHello(matchingHashes: false);

        Assert.Equal(ConnectionState.Stopped, manager.State);
        Assert.Equal("Runtime version mismatch. Rebuild Runtime.", manager.StopReason);
        Assert.Equal(0, _time.ActiveTimerCount);
    }

    [Fact]
    public void Disconnect_WhileConnected_MakesTheStateStopped()
    {
        using var manager = CreateManager();
        manager.Start();
        _runtime.SendHello(matchingHashes: true);
        _runtime.SendRuntimeReady();

        _runtime.Endpoint.RaiseDisconnected();

        Assert.Equal(ConnectionState.Stopped, manager.State);
        Assert.Contains("lost", manager.StopReason);
    }

    [Fact]
    public void RuntimeExit_BeforeReady_MakesTheStateStopped_WithTheExitCode()
    {
        using var manager = CreateManager();
        manager.Start();

        _runtime.Launcher.Process!.Exit(7);

        Assert.Equal(ConnectionState.Stopped, manager.State);
        Assert.Contains("exit code 7", manager.StopReason);
    }

    [Fact]
    public void LaunchFailure_MakesTheStateStopped_WithTheReason()
    {
        _runtime.Launcher.FailToStart = true;
        using var manager = CreateManager();

        manager.Start();

        Assert.Equal(ConnectionState.Stopped, manager.State);
        Assert.Contains("Runtime.exe", manager.StopReason);
        Assert.Equal(0, _time.ActiveTimerCount);
    }

    [Fact]
    public void NoSpawn_DoesNotLaunch_AndWaitsWithoutALimitUntilTheRuntimeConnects()
    {
        using var manager = CreateManager(new RuntimeConnectionOptions { Spawn = false, Session = "dev" });
        manager.Start();

        Assert.Empty(_runtime.Launcher.Requests);
        Assert.Equal("dev", manager.Session);
        _time.Advance(TimeSpan.FromHours(1));
        Assert.Equal(ConnectionState.Connecting, manager.State);

        _runtime.SendHello(matchingHashes: true);
        _runtime.SendRuntimeReady();
        Assert.Equal(ConnectionState.Connected, manager.State);
    }

    [Fact]
    public void Start_Twice_Throws()
    {
        using var manager = CreateManager();
        manager.Start();

        Assert.Throws<InvalidOperationException>(manager.Start);
    }

    [Fact]
    public void Dispose_AsksTheConnectedRuntimeToShutDown_ClosesTheEndpoint_AndKillsTheProcess()
    {
        var manager = CreateManager();
        manager.Start();
        _runtime.SendHello(matchingHashes: true);
        _runtime.SendRuntimeReady();

        manager.Dispose();

        var shutdown = Assert.Single(_runtime.Endpoint.SentEnvelopes, e => e.Type == Shutdown.MessageType);
        Assert.Equal(EnvelopeKind.Command, shutdown.Kind);
        Assert.True(_runtime.Endpoint.IsDisposed);
        Assert.True(_runtime.Launcher.Process!.HasExited);
    }

    [Fact]
    public async Task WaitForStateAsync_CompletesWhenTheStateIsReached_AndThrowsOnTimeout()
    {
        using var manager = CreateManager();
        manager.Start();
        var waiting = manager.WaitForStateAsync(ConnectionState.Connected, TimeSpan.FromSeconds(5));
        Assert.False(waiting.IsCompleted);

        _runtime.SendHello(matchingHashes: true);
        _runtime.SendRuntimeReady();
        await waiting;

        using var stopped = CreateManager();
        await Assert.ThrowsAsync<TimeoutException>(() => stopped.WaitForStateAsync(ConnectionState.Connected, TimeSpan.FromMilliseconds(50)));
    }
}
