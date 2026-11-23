using SDEngine.Editor.Core.Protocol;

namespace SDEngine.Editor.Core.Connection;

/// <summary>ランタイムのハングの状態（21_通信と同期 3.4 節「ハングと孤児」）。</summary>
public enum HangState
{
    Responsive,
    NotResponding,
    MainLoopStalled,
    StoppedInDebugger,
}

/// <summary><see cref="HangDetector"/> の時間（暫定値（案）。測った値を記録し、最後の人の確認で決める）。</summary>
public sealed record HangDetectorOptions
{
    /// <summary>心拍が途絶えてから「応答なし」にするまで（暫定値（案）3 秒）。</summary>
    public TimeSpan NotRespondingAfter { get; init; } = TimeSpan.FromSeconds(3);

    /// <summary>心拍は来るが <c>frameIndex</c> が進まないとき、「メインループの停止」にするまで（暫定値（案）10 秒）。</summary>
    public TimeSpan MainLoopStalledAfter { get; init; } = TimeSpan.FromSeconds(10);

    /// <summary><c>busy</c> が <see cref="HangDetector.BusyUnknown"/>（長さの分からない予告）のときに待つ長さ（暫定値（案）60 秒）。</summary>
    public TimeSpan BusyDefault { get; init; } = TimeSpan.FromSeconds(60);

    /// <summary>状態を見直す間隔。</summary>
    public TimeSpan PollInterval { get; init; } = TimeSpan.FromMilliseconds(500);
}

/// <summary>
/// ランタイムのハングの検知。ランタイムのネットワークスレッドが返す <c>Heartbeat</c> を見て、心拍が途絶えたら「応答なし」、
/// 心拍は来るのに <c>frameIndex</c> が進まなければ「メインループの停止」にする。<c>busy</c>（待ってほしいミリ秒）の予告があれば、
/// その時間まで待つ。デバッガがつながっていれば、どちらも「デバッガで停止中」にする。
/// 自動では何もしない。[待つ] / [強制終了して再起動] は利用者が選ぶ（X-16）ので、このクラスはプロセスを終わらせない。
/// </summary>
public sealed class HangDetector : IDisposable
{
    /// <summary><c>Heartbeat.busy</c> がこの値のときは、予告はあるが長さが分からない。<see cref="HangDetectorOptions.BusyDefault"/> だけ待つ。</summary>
    public const int BusyUnknown = -1;

    private readonly TimeProvider _time;
    private readonly Func<IRuntimeProcess?> _process;
    private readonly IDebuggerProbe _probe;
    private readonly HangDetectorOptions _options;
    private readonly ITimer _timer;
    private readonly Lock _gate = new();
    private DateTimeOffset _lastHeartbeat;
    private DateTimeOffset _lastProgress;
    private DateTimeOffset _busyUntil;
    private int? _lastFrameIndex;
    private HangState _reported = HangState.Responsive;
    private IRuntimeChannel? _channel;

    public HangDetector(TimeProvider time, IRuntimeProcess process, IDebuggerProbe probe, HangDetectorOptions? options = null)
        : this(time, () => process, probe, options)
    {
    }

    /// <param name="time">時計。</param>
    /// <param name="process">今のランタイムのプロセス（再起動で替わる）。デバッガの判別に使う。null なら、つながっていないものとする。</param>
    /// <param name="probe">デバッガの判別。</param>
    /// <param name="options">時間。</param>
    public HangDetector(TimeProvider time, Func<IRuntimeProcess?> process, IDebuggerProbe probe, HangDetectorOptions? options = null)
    {
        _time = time;
        _process = process;
        _probe = probe;
        _options = options ?? new HangDetectorOptions();
        ResetCore();
        _timer = time.CreateTimer(_ => Raise(), null, _options.PollInterval, _options.PollInterval);
    }

    /// <summary>状態が変わったとき。呼ばれるスレッドは決まっていない（タイマーのスレッド）。</summary>
    public event Action<HangState>? StateChanged;

    /// <summary>今の状態。見るたびに、時計から求める。</summary>
    public HangState State
    {
        get
        {
            return Evaluate();
        }
    }

    /// <summary>チャネルの <c>Heartbeat</c> を見る。</summary>
    public void Attach(IRuntimeChannel channel)
    {
        _channel = channel;
        channel.MessageReceived += OnMessageReceived;
    }

    /// <summary>新しい接続を始めたとき。今から数え直す。</summary>
    public void Reset()
    {
        ResetCore();
        Raise();
    }

    /// <summary>[待つ]。今から数え直す。</summary>
    public void Wait() => Reset();

    /// <summary>ランタイムの心拍。<paramref name="busyMilliseconds"/> は <c>Heartbeat.busy</c>。</summary>
    public void OnHeartbeat(int frameIndex, int busyMilliseconds = 0)
    {
        lock (_gate)
        {
            var now = _time.GetUtcNow();
            _lastHeartbeat = now;
            if (_lastFrameIndex != frameIndex)
            {
                _lastFrameIndex = frameIndex;
                _lastProgress = now;
                // 進んだので、前の予告は終わった。
                _busyUntil = DateTimeOffset.MinValue;
            }
            if (busyMilliseconds != 0)
            {
                var wait = busyMilliseconds == BusyUnknown ? _options.BusyDefault : TimeSpan.FromMilliseconds(busyMilliseconds);
                var until = now + wait;
                if (until > _busyUntil)
                {
                    _busyUntil = until;
                }
            }
        }
        Raise();
    }

    public void Dispose()
    {
        _timer.Dispose();
        if (_channel is not null)
        {
            _channel.MessageReceived -= OnMessageReceived;
            _channel = null;
        }
    }

    private void ResetCore()
    {
        lock (_gate)
        {
            var now = _time.GetUtcNow();
            _lastHeartbeat = now;
            _lastProgress = now;
            _busyUntil = DateTimeOffset.MinValue;
            _lastFrameIndex = null;
        }
    }

    private void OnMessageReceived(Envelope envelope)
    {
        if (envelope.Kind != EnvelopeKind.Event || envelope.Type != Heartbeat.MessageType)
        {
            return;
        }
        try
        {
            var heartbeat = envelope.ReadBody<Heartbeat>();
            OnHeartbeat(heartbeat.FrameIndex, heartbeat.Busy);
        }
        catch (System.Text.Json.JsonException)
        {
            // 読めない心拍は、届かなかったものとして扱う。
        }
    }

    private void Raise()
    {
        // _process() と IsDebuggerAttached は _gate の外で呼ぶ（manager の _gate とのロック順の逆転を避ける）。
        var state = Evaluate();
        lock (_gate)
        {
            if (state == _reported)
            {
                return;
            }
            _reported = state;
        }
        StateChanged?.Invoke(state);
    }

    // _gate は時刻の判定だけで持ち、外部の呼び出し（_process、デバッガの判別）はロックの外で行う。
    private HangState Evaluate()
    {
        bool notResponding;
        bool stalled;
        lock (_gate)
        {
            var now = _time.GetUtcNow();
            notResponding = now >= Later(_lastHeartbeat + _options.NotRespondingAfter, _busyUntil);
            stalled = now >= Later(_lastProgress + _options.MainLoopStalledAfter, _busyUntil);
        }
        if (!notResponding && !stalled)
        {
            return HangState.Responsive;
        }
        var process = _process();
        if (process is not null && _probe.IsDebuggerAttached(process.Id))
        {
            return HangState.StoppedInDebugger;
        }
        return notResponding ? HangState.NotResponding : HangState.MainLoopStalled;
    }

    private static DateTimeOffset Later(DateTimeOffset a, DateTimeOffset b) => a > b ? a : b;
}
