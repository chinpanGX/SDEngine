using System.Net.Sockets;
using System.Security.Cryptography;
using System.Windows.Input;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Protocol;

namespace SDEngine.Editor.Core.Connection;

/// <summary>ランタイムとの接続の状態。</summary>
public enum ConnectionState
{
    Stopped,
    Connecting,
    Connected,
}

/// <summary>
/// <see cref="RuntimeConnectionManager"/> の設定。時間は暫定値（案）で、測った値を記録し、最後の人の確認で決める。
/// </summary>
public sealed record RuntimeConnectionOptions
{
    /// <summary>true ならエディタがランタイムを起動する。false は開発用の入口（<c>--no-spawn</c>）で、ランタイムが自分でつなぎに来るのを待つ。</summary>
    public bool Spawn { get; init; } = true;

    /// <summary>乱数のトークン。null なら、<see cref="RuntimeConnectionManager.NewSessionToken"/> で作る。</summary>
    public string? Session { get; init; }

    /// <summary>ランタイムの起動の引数に、そのまま足す（<c>--null-render</c> など）。</summary>
    public IReadOnlyList<string> RuntimeArguments { get; init; } = [];

    /// <summary>起動から接続まで（暫定値（案）10 秒）。</summary>
    public TimeSpan ConnectTimeout { get; init; } = TimeSpan.FromSeconds(10);

    /// <summary>初期化の進捗が止まってよい長さ。<c>InitProgress</c> が来るたびに延びる（暫定値（案）15 秒）。</summary>
    public TimeSpan InitProgressTimeout { get; init; } = TimeSpan.FromSeconds(15);

    /// <summary>接続から <c>RuntimeReady</c> までの全体の上限（暫定値（案）120 秒）。</summary>
    public TimeSpan InitTotalTimeout { get; init; } = TimeSpan.FromSeconds(120);

    /// <summary>エディタのプロセス ID。ランタイムの見張りに渡す。</summary>
    public int EditorPid { get; init; } = Environment.ProcessId;

    /// <summary>
    /// 閉じるときに、<c>Shutdown</c> を送ってランタイムが終わるのを待つ長さ。過ぎたら強制終了する。
    /// 3 秒は暫定値（案）。
    /// </summary>
    public TimeSpan ShutdownWait { get; init; } = TimeSpan.FromSeconds(3);
}

/// <summary>
/// ランタイムの起動と接続の管理。<see cref="IRuntimeEndpoint"/> で 127.0.0.1 の port 0 に待ち受け、
/// OS が割り当てたポートと乱数のトークン、自分の PID を引数にランタイムを起動し、<c>Hello</c> → <c>HelloAck</c>（待ち受けの側）→
/// <c>InitProgress</c> → <c>RuntimeReady</c> の順を見て、状態（Connecting / Connected / Stopped）を持つ。
/// 全体送り（<see cref="IConnectSync"/>。<see cref="AttachSync"/> で渡す）があれば、<c>RuntimeReady</c> のあとに接続のときの全体送りを始め、
/// その <c>SyncApplied</c> を受けたときに Connected にする。無いときは、<c>RuntimeReady</c> で Connected にする。
/// 状態の変更は、待ち受けのイベントと同じ <see cref="SynchronizationContext"/>（UI スレッド）で起こす。時計は <see cref="TimeProvider"/> で替えられる。
/// </summary>
public sealed class RuntimeConnectionManager : IDisposable
{
    private readonly IRuntimeProcessLauncher _launcher;
    private readonly IRuntimeEndpoint _endpoint;
    private readonly TimeProvider _time;
    private readonly RuntimeConnectionOptions _options;
    private readonly SynchronizationContext? _context;
    private readonly IDisposable? _ownedContext;
    private readonly Lock _gate = new();
    private ITimer? _connectTimer;
    private ITimer? _progressTimer;
    private ITimer? _totalTimer;
    private IRuntimeProcess? _process;
    private ConnectionState _state = ConnectionState.Stopped;
    private string? _stopReason;
    private bool _started;
    private bool _transportConnected;
    private bool _disposed;
    private IConnectSync? _sync;
    private Action<int>? _exitedHandler;
    private int? _exitCode;
    private readonly RelayCommand _restart;

    /// <param name="context">状態の変更とタイムアウトを戻す先。null のときは、呼ばれたスレッドでそのまま行う。</param>
    public RuntimeConnectionManager(
        IRuntimeProcessLauncher launcher, IRuntimeEndpoint endpoint, TimeProvider? time = null,
        RuntimeConnectionOptions? options = null, SynchronizationContext? context = null)
        : this(launcher, endpoint, time, options, context, null)
    {
    }

    private RuntimeConnectionManager(
        IRuntimeProcessLauncher launcher, IRuntimeEndpoint endpoint, TimeProvider? time,
        RuntimeConnectionOptions? options, SynchronizationContext? context, IDisposable? ownedContext)
    {
        _launcher = launcher;
        _endpoint = endpoint;
        _time = time ?? TimeProvider.System;
        _options = options ?? new RuntimeConnectionOptions();
        Session = _options.Session ?? NewSessionToken();
        _context = context;
        _ownedContext = ownedContext;
        _endpoint.Connected += OnTransportConnected;
        _endpoint.Disconnected += OnTransportDisconnected;
        _endpoint.MessageReceived += OnMessageReceived;
        _endpoint.HandshakeRejected += OnHandshakeRejected;
        _restart = new RelayCommand(Restart, CanRestart);
    }

    /// <summary>
    /// 接続のときの全体送りを渡す。<see cref="Start"/> の前に呼ぶ。渡したあとは、<c>RuntimeReady</c> で全体送りを始め、
    /// <see cref="IConnectSync.ConnectSyncApplied"/> で Connected にする。<see cref="IConnectSync.ConnectSyncFailed"/> では止まる（Stopped）。
    /// </summary>
    /// <exception cref="InvalidOperationException">すでに始めている、または渡している。</exception>
    public void AttachSync(IConnectSync sync)
    {
        lock (_gate)
        {
            if (_started || _sync is not null)
            {
                throw new InvalidOperationException("全体送りは、始める前に 1 つだけ渡せる");
            }
            _sync = sync;
        }
        sync.ConnectSyncApplied += OnConnectSyncApplied;
        sync.ConnectSyncFailed += OnConnectSyncFailed;
    }

    /// <summary>今の状態。始める前は Stopped。</summary>
    public ConnectionState State
    {
        get
        {
            lock (_gate)
            {
                return _state;
            }
        }
    }

    /// <summary>止まった理由（利用者に見せる説明）。止まっていないときは null。</summary>
    public string? StopReason
    {
        get
        {
            lock (_gate)
            {
                return _stopReason;
            }
        }
    }

    /// <summary>止まったときのランタイムの終了コード（停止の表示に出す）。まだ分からない、止まっていない、エディタが強制終了した、のときは null か、そのときの値。</summary>
    public int? ExitCode
    {
        get
        {
            lock (_gate)
            {
                return _exitCode;
            }
        }
    }

    /// <summary>ランタイムを起動するときに渡す引数。</summary>
    public IReadOnlyList<string> RuntimeArguments => _options.RuntimeArguments;

    /// <summary>今のランタイムのプロセス。起動していない、起動に失敗したときは null。再起動で替わる。</summary>
    public IRuntimeProcess? Process
    {
        get
        {
            lock (_gate)
            {
                return _process;
            }
        }
    }

    /// <summary>
    /// 再起動のボタン。止まっている間だけ使える。押すと、ランタイムを起動し直し、接続したら全体送りをやり直す
    /// （きっかけ <c>Connect</c>）。自動では押さない。
    /// </summary>
    public ICommand RestartCommand => _restart;

    /// <summary>ランタイムとの接続が切れた（Stopped になった）とき。状態の通知（<see cref="StateChanged"/>）のあとに起こす。ギズモのドラッグの取りやめなどが受ける。</summary>
    public event Action? Disconnected;

    /// <summary>止まったあとで、終了コードが分かったとき。</summary>
    public event Action? StopInfoChanged;

    /// <summary>ランタイムに渡す乱数のトークン。<see cref="HandshakeValidator"/> も、これと同じ値を期待する。</summary>
    public string Session { get; }

    /// <summary>ランタイムと送受信する窓口。ViewModel に渡す。</summary>
    public IRuntimeChannel Channel => _endpoint;

    /// <summary>状態が変わったとき。引数は新しい状態。</summary>
    public event Action<ConnectionState>? StateChanged;

    /// <summary>乱数の 128 bit を、16 進の小文字 32 桁にしたもの。</summary>
    public static string NewSessionToken() => Convert.ToHexStringLower(RandomNumberGenerator.GetBytes(16));

    /// <summary>
    /// 起動の設定から、本物の待ち受けと起動を持つ管理を作る。呼ぶのは UI スレッド。
    /// <paramref name="context"/> が null のときは、イベントを順に戻す専用のスレッドを、この管理が持つ。
    /// </summary>
    public static RuntimeConnectionManager Create(
        RuntimeStartupOptions startup, SynchronizationContext? context = null, IHandshakeHashSource? hashes = null)
    {
        var session = startup.Spawn ? NewSessionToken() : RuntimeStartupOptions.DevelopmentSession;
        SerialSynchronizationContext? owned = null;
        if (context is null)
        {
            owned = new SerialSynchronizationContext();
            context = owned;
        }
        RuntimeListener? listener = null;
        try
        {
            var validator = new HandshakeValidator(hashes ?? new FileHandshakeHashSource(), session);
            listener = new RuntimeListener(startup.Port ?? 0, context, validator);
            return new RuntimeConnectionManager(
                new RuntimeProcessLauncher(startup.RuntimeExePath),
                new RuntimeListenerEndpoint(listener),
                TimeProvider.System,
                new RuntimeConnectionOptions
                {
                    Spawn = startup.Spawn,
                    Session = session,
                    RuntimeArguments = startup.RuntimeArguments,
                    EditorPid = startup.EditorPid ?? Environment.ProcessId,
                },
                context,
                owned);
        }
        catch
        {
            listener?.Dispose();
            owned?.Dispose();
            throw;
        }
    }

    /// <summary>統合テスト用。実際の <c>Runtime.exe</c> を、<paramref name="runtimeArguments"/>（<c>--null-render</c> など）付きで起動する管理を作る。</summary>
    public static RuntimeConnectionManager CreateForRealRuntime(string runtimeExePath, params string[] runtimeArguments)
    {
        return Create(new RuntimeStartupOptions { RuntimeExePath = runtimeExePath, RuntimeArguments = runtimeArguments });
    }

    /// <summary>待ち受けを始め、状態を Connecting にして、ランタイムを起動する。一度だけ呼べる。</summary>
    /// <exception cref="InvalidOperationException">すでに始めている。</exception>
    public void Start()
    {
        lock (_gate)
        {
            ObjectDisposedException.ThrowIf(_disposed, this);
            if (_started)
            {
                throw new InvalidOperationException("RuntimeConnectionManager はすでに始めている");
            }
            _started = true;
            SetState(ConnectionState.Connecting);
            if (_options.Spawn)
            {
                // 起動から接続までと、全体の上限は、起動の前から数える。
                _connectTimer = CreateTimer(_options.ConnectTimeout, TimeoutKind.Connect);
                _totalTimer = CreateTimer(_options.InitTotalTimeout, TimeoutKind.Total);
            }
        }

        try
        {
            _endpoint.Start();
        }
        catch (SocketException exception)
        {
            Stop($"Could not listen for Runtime: {exception.Message}", killProcess: false);
            return;
        }
        if (!_options.Spawn)
        {
            return;
        }
        LaunchProcess();
    }

    // ランタイムを起動して、終了を見張る。起動できなければ止まる。
    private void LaunchProcess()
    {
        IRuntimeProcess process;
        try
        {
            process = _launcher.Start(new RuntimeLaunchRequest(
                _endpoint.Port, Session, _options.EditorPid, _options.RuntimeArguments));
        }
        catch (Exception exception) when (exception is IOException or InvalidOperationException
            or System.ComponentModel.Win32Exception or PlatformNotSupportedException)
        {
            Stop($"Could not start Runtime.exe: {exception.Message}", killProcess: false);
            return;
        }
        Action<int> handler = exitCode => OnProcessExited(process, exitCode);
        lock (_gate)
        {
            _process = process;
            _exitedHandler = handler;
        }
        process.Exited += handler;
        if (process.HasExited)
        {
            // 購読する前に終わっていた。終了コードは分からない。
            OnProcessExited(process, -1);
        }
    }

    private bool CanRestart()
    {
        lock (_gate)
        {
            return _state == ConnectionState.Stopped && _started && _options.Spawn && !_disposed;
        }
    }

    /// <summary>
    /// 止まっているランタイムを起動し直す（<see cref="RestartCommand"/> と同じ）。待ち受けはそのままで、状態を Connecting に戻し、
    /// ランタイムを起動する。止まっていないとき、始めていないとき、閉じたあと、ランタイムを起動しない入口（<c>--no-spawn</c>）では何もしない。
    /// </summary>
    public void Restart()
    {
        IRuntimeProcess? old;
        Action<int>? oldHandler;
        lock (_gate)
        {
            if (!CanRestart())
            {
                return;
            }
            old = _process;
            oldHandler = _exitedHandler;
            _process = null;
            _exitedHandler = null;
            _stopReason = null;
            _exitCode = null;
            _transportConnected = false;
            _connectTimer = CreateTimer(_options.ConnectTimeout, TimeoutKind.Connect);
            _totalTimer = CreateTimer(_options.InitTotalTimeout, TimeoutKind.Total);
            SetState(ConnectionState.Connecting);
        }
        if (old is not null)
        {
            if (oldHandler is not null)
            {
                old.Exited -= oldHandler;
            }
            old.Kill();
            old.Dispose();
        }
        LaunchProcess();
    }

    /// <summary>
    /// 応答しないランタイムを、利用者が選んで強制終了し、起動し直す（[強制終了して再起動]）。自動では呼ばない。
    /// </summary>
    public void ForceRestart()
    {
        Stop("Runtime was force-quit.", killProcess: true);
        Restart();
    }

    /// <summary>
    /// 動いているランタイム（つないでいる途中を含む）を終わらせて、起動し直す。起動し直したあとは、止まったあとの再起動と同じ流れで、全体を送り直す。
    /// 止まっているとき、始めていないとき、閉じたあと、ランタイムを起動しない入口（<c>--no-spawn</c>）では何もしない。
    /// 止まっているランタイムを起動し直すのは、利用者のボタン（<see cref="Restart"/>）だけにするため。
    /// </summary>
    /// <param name="reason">起動し直すまでのあいだ、止まった理由として見える文。</param>
    public void RestartRunning(string reason)
    {
        lock (_gate)
        {
            if (_state == ConnectionState.Stopped || !_started || !_options.Spawn || _disposed)
            {
                return;
            }
        }
        Stop(reason, killProcess: true);
        Restart();
    }

    /// <summary>状態が <paramref name="state"/> になるまで待つ。<paramref name="timeout"/> までに ならなければ <see cref="TimeoutException"/>。</summary>
    /// <exception cref="InvalidOperationException">待つ前に Stopped になった（<paramref name="state"/> が Stopped のときを除く）。</exception>
    public async Task WaitForStateAsync(ConnectionState state, TimeSpan timeout)
    {
        var reached = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        void OnChanged(ConnectionState changed)
        {
            if (changed == state)
            {
                reached.TrySetResult();
            }
            else if (changed == ConnectionState.Stopped)
            {
                reached.TrySetException(new InvalidOperationException($"Runtime が止まった: {StopReason}"));
            }
        }

        StateChanged += OnChanged;
        try
        {
            if (State == state)
            {
                return;
            }
            try
            {
                await reached.Task.WaitAsync(timeout);
            }
            catch (TimeoutException)
            {
                throw new TimeoutException($"{timeout.TotalSeconds} 秒以内に {state} にならなかった（今は {State}。{StopReason}）");
            }
        }
        finally
        {
            StateChanged -= OnChanged;
        }
    }

    /// <summary>
    /// 閉じる。接続していれば <c>Shutdown</c> を送り、少し待ってから、まだ動いていれば強制終了する。待ち受けも閉じる。
    /// 状態の変更は通知しない。
    /// </summary>
    public void Dispose()
    {
        bool connected;
        IRuntimeProcess? process;
        Action<int>? exitedHandler;
        lock (_gate)
        {
            if (_disposed)
            {
                return;
            }
            _disposed = true;
            connected = _state == ConnectionState.Connected;
            process = _process;
            exitedHandler = _exitedHandler;
            CancelTimers();
        }
        _endpoint.Connected -= OnTransportConnected;
        _endpoint.Disconnected -= OnTransportDisconnected;
        _endpoint.MessageReceived -= OnMessageReceived;
        _endpoint.HandshakeRejected -= OnHandshakeRejected;
        if (_sync is not null)
        {
            _sync.ConnectSyncApplied -= OnConnectSyncApplied;
            _sync.ConnectSyncFailed -= OnConnectSyncFailed;
        }
        if (process is not null && exitedHandler is not null)
        {
            process.Exited -= exitedHandler;
        }

        var exited = false;
        if (connected)
        {
            var shutdown = Envelope.Create(EnvelopeKind.Command, Shutdown.MessageType, new Shutdown { Reason = "Editor is closing" });
            if (_endpoint.Send(shutdown) == SendResult.Sent && process is not null)
            {
                exited = process.WaitForExit(_options.ShutdownWait);
            }
        }
        _endpoint.Dispose();
        if (process is not null)
        {
            if (!exited)
            {
                process.Kill();
            }
            process.Dispose();
        }
        _ownedContext?.Dispose();
    }

    private enum TimeoutKind
    {
        Connect,
        Progress,
        Total,
    }

    // 呼ぶときは _gate を持っている。
    private ITimer CreateTimer(TimeSpan dueTime, TimeoutKind kind)
    {
        return _time.CreateTimer(_ => Post(() => OnTimeout(kind)), null, dueTime, Timeout.InfiniteTimeSpan);
    }

    // 呼ぶときは _gate を持っている。
    private void CancelTimers()
    {
        _connectTimer?.Dispose();
        _connectTimer = null;
        _progressTimer?.Dispose();
        _progressTimer = null;
        _totalTimer?.Dispose();
        _totalTimer = null;
    }

    // 呼ぶときは _gate を持っている。
    private void SetState(ConnectionState state)
    {
        if (_state == state)
        {
            return;
        }
        _state = state;
        StateChanged?.Invoke(state);
        _restart.NotifyCanExecuteChanged();
    }

    private void Post(Action action)
    {
        if (_context is null)
        {
            action();
        }
        else
        {
            _context.Post(_ => action(), null);
        }
    }

    private void Stop(string reason, bool killProcess)
    {
        IRuntimeProcess? process;
        lock (_gate)
        {
            if (_state == ConnectionState.Stopped)
            {
                // 最初の理由を残す（断られたあとの切断で、理由を上書きしない）。
                return;
            }
            _stopReason = reason;
            process = _process;
            CancelTimers();
            SetState(ConnectionState.Stopped);
        }
        Disconnected?.Invoke();
        if (killProcess)
        {
            process?.Kill();
        }
    }

    private void OnTimeout(TimeoutKind kind)
    {
        string reason;
        lock (_gate)
        {
            if (_state != ConnectionState.Connecting || _disposed)
            {
                return;
            }
            reason = kind switch
            {
                TimeoutKind.Connect => $"Runtime did not connect within {Seconds(_options.ConnectTimeout)} seconds.",
                TimeoutKind.Progress => $"Runtime initialization stalled for {Seconds(_options.InitProgressTimeout)} seconds.",
                _ => $"Runtime initialization did not finish within {Seconds(_options.InitTotalTimeout)} seconds.",
            };
        }
        Stop(reason, killProcess: true);
    }

    private static int Seconds(TimeSpan span) => (int)span.TotalSeconds;

    // つながった。Hello が先に届いたときも同じ扱いにする（2 つのイベントは、別のスレッドから投げられる）。
    private void OnTransportConnected()
    {
        lock (_gate)
        {
            if (_state != ConnectionState.Connecting || _transportConnected || _disposed)
            {
                return;
            }
            _transportConnected = true;
            _connectTimer?.Dispose();
            _connectTimer = null;
            _progressTimer = CreateTimer(_options.InitProgressTimeout, TimeoutKind.Progress);
            // 開発用の入口は、起動を待たないので、全体の上限はつながったときから数える。
            _totalTimer ??= CreateTimer(_options.InitTotalTimeout, TimeoutKind.Total);
        }
    }

    private void OnTransportDisconnected()
    {
        lock (_gate)
        {
            // 再起動した直後に、前のランタイムの接続の終わりが届くことがある。新しいランタイムはまだつながっていないので、止めない。
            if (_state == ConnectionState.Connecting && !_transportConnected)
            {
                return;
            }
        }
        Stop("Runtime connection lost.", killProcess: true);
    }

    private void OnHandshakeRejected(HelloRejectCode code, string message)
    {
        // ランタイムは断られると自分で終わる。理由は、利用者に見せる説明のまま持つ。
        Stop(message, killProcess: false);
    }

    private void OnProcessExited(IRuntimeProcess process, int exitCode)
    {
        Post(() =>
        {
            bool wasConnected;
            bool alreadyStopped;
            lock (_gate)
            {
                if (!ReferenceEquals(_process, process) || _disposed)
                {
                    // 再起動で替わった、前のランタイムの終了。
                    return;
                }
                _exitCode = exitCode;
                wasConnected = _state == ConnectionState.Connected;
                alreadyStopped = _state == ConnectionState.Stopped;
            }
            Stop(
                wasConnected
                    ? $"Runtime exited unexpectedly (exit code {exitCode})."
                    : $"Runtime exited before it was ready (exit code {exitCode}).",
                killProcess: false);
            if (alreadyStopped)
            {
                // 切断を先に見つけていた。終了コードだけが、あとから分かった。
                StopInfoChanged?.Invoke();
            }
        });
    }

    private void OnMessageReceived(Envelope envelope)
    {
        switch (envelope.Type)
        {
            case Hello.MessageType:
                OnTransportConnected();
                break;
            case InitProgress.MessageType:
                lock (_gate)
                {
                    // 進捗が来るたびに、「止まった」の待ちを延ばす。全体の上限は延ばさない。
                    _progressTimer?.Change(_options.InitProgressTimeout, Timeout.InfiniteTimeSpan);
                }
                break;
            case RuntimeReady.MessageType:
                IConnectSync? sync;
                lock (_gate)
                {
                    if (_state != ConnectionState.Connecting || _disposed)
                    {
                        break;
                    }
                    CancelTimers();
                    sync = _sync;
                    if (sync is null)
                    {
                        SetState(ConnectionState.Connected);
                    }
                }
                // 初期化は終わった。全体送りの適用を待って Connected にする（接続のときの全体送りの失敗は、止まる理由になる）。
                sync?.StartConnectSync();
                break;
        }
    }

    private void OnConnectSyncApplied()
    {
        lock (_gate)
        {
            if (_state != ConnectionState.Connecting || _disposed)
            {
                return;
            }
            SetState(ConnectionState.Connected);
        }
    }

    private void OnConnectSyncFailed(string reason)
    {
        Stop(reason, killProcess: true);
    }
}
