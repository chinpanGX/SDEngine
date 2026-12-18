using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Scripts;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Scripts;

// ビルドが通ったときのランタイムの再起動。接続と再生の状態は、差し替えて確かめる。
public sealed class ScriptRestartPolicyTests
{
    private static readonly ScriptBuildResult Success = new([], ["Assets/A.cpp"]);
    private static readonly ScriptBuildResult Failure = new([new ScriptBuildError("Assets/A.cpp", 1, "error")], []);

    private bool _running = true;
    private bool _playing;
    private int _restarts;

    private ScriptRestartPolicy CreatePolicy() => new(() => _running, () => _playing, () => _restarts++);

    [Fact]
    public void BuildSucceeded_WhileEditing_RestartsOnce()
    {
        var policy = CreatePolicy();

        policy.OnBuildCompleted(Success);

        Assert.Equal(1, _restarts);
        // 再生していないので、再生の状態の通知が来ても、もう一度は再起動しない。
        policy.OnPlayStateChanged();
        Assert.Equal(1, _restarts);
    }

    [Fact]
    public void BuildSucceeded_WhilePlaying_RestartsOnceWhenPlayStops()
    {
        var policy = CreatePolicy();
        _playing = true;

        policy.OnBuildCompleted(Success);
        policy.OnBuildCompleted(Success);
        // 一時停止と再開のような、再生中のままの変化では再起動しない。
        policy.OnPlayStateChanged();
        Assert.Equal(0, _restarts);

        _playing = false;
        policy.OnPlayStateChanged();
        Assert.Equal(1, _restarts);

        policy.OnPlayStateChanged();
        Assert.Equal(1, _restarts);
    }

    [Fact]
    public void BuildFailed_DoesNotRestart()
    {
        var policy = CreatePolicy();

        policy.OnBuildCompleted(Failure);
        _playing = true;
        policy.OnBuildCompleted(Failure);
        _playing = false;
        policy.OnPlayStateChanged();

        Assert.Equal(0, _restarts);
    }

    [Fact]
    public void RuntimeStopped_DoesNotRestart()
    {
        var policy = CreatePolicy();
        _running = false;

        policy.OnBuildCompleted(Success);

        Assert.Equal(0, _restarts);
    }

    [Fact]
    public void RuntimeStoppedWhilePlaying_DoesNotRestartWhenPlayStops()
    {
        var policy = CreatePolicy();
        _playing = true;
        policy.OnBuildCompleted(Success);

        // 再生中にランタイムが落ちた。再生の状態は停止に戻るが、起動し直すのは利用者のボタン。
        _running = false;
        _playing = false;
        policy.OnPlayStateChanged();
        _running = true;
        policy.OnPlayStateChanged();

        Assert.Equal(0, _restarts);
    }

    [Fact]
    public void RestartRunning_KillsTheConnectedRuntime_AndStartsANewOne()
    {
        var runtime = new FakeRuntime();
        using var manager = new RuntimeConnectionManager(runtime.Launcher, runtime.Endpoint, new TestTimeProvider());
        manager.Start();
        runtime.SendHello(matchingHashes: true);
        runtime.SendRuntimeReady();
        runtime.CompleteInitialSync();
        var old = runtime.Launcher.Process!;

        manager.RestartRunning("Restarting Runtime to load the rebuilt scripts.");

        Assert.True(old.WasKilled);
        Assert.Equal(2, runtime.Launcher.Requests.Count);
        Assert.Equal(ConnectionState.Connecting, manager.State);
        Assert.Null(manager.StopReason);
    }

    [Fact]
    public void RestartRunning_WhenStopped_DoesNothing()
    {
        var runtime = new FakeRuntime();
        using var manager = new RuntimeConnectionManager(runtime.Launcher, runtime.Endpoint, new TestTimeProvider());
        manager.Start();
        runtime.Launcher.Process!.Exit(1);
        Assert.Equal(ConnectionState.Stopped, manager.State);

        manager.RestartRunning("Restarting Runtime to load the rebuilt scripts.");

        Assert.Single(runtime.Launcher.Requests);
        Assert.Equal(ConnectionState.Stopped, manager.State);
    }
}
