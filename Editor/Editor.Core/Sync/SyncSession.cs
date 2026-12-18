using System.Text;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Sync;

/// <summary>
/// <see cref="SyncSession"/> の設定。時間と回数は暫定値（案）で、測った値を記録し、最後の人の確認で決める。
/// </summary>
public sealed record SyncSessionOptions
{
    /// <summary>digest を確かめる間隔（暫定値（案）5 秒）。</summary>
    public TimeSpan DigestInterval { get; init; } = TimeSpan.FromSeconds(5);

    /// <summary>いちばん古い未確認の seq を、ack の遅れとみなす長さ（暫定値（案）5 秒）。</summary>
    public TimeSpan AckStallTimeout { get; init; } = TimeSpan.FromSeconds(5);

    /// <summary>自動の全体送り直しを止める、連続の失敗の数と、送り直しの数（暫定値（案）3 回）。</summary>
    public int MaxAutomaticAttempts { get; init; } = 3;

    /// <summary>「60 秒以内に 3 回送り直した」の 60 秒（暫定値（案））。</summary>
    public TimeSpan AttemptWindow { get; init; } = TimeSpan.FromSeconds(60);

    /// <summary>SyncChunk の大きさ（暫定値（案）256 KiB 程度）。</summary>
    public int ChunkBytes { get; init; } = 256 * 1024;

    /// <summary>時間を見る間隔。時計を進めるテストでも、この間隔ごとに <see cref="SyncSession.Tick"/> が呼ばれる。</summary>
    public TimeSpan TickInterval { get; init; } = TimeSpan.FromMilliseconds(250);
}

/// <summary>全体送り直しの状態。</summary>
public enum SyncState
{
    /// <summary>まだ全体を送っていない（つないだばかり、または切れた）。編集は、全体送りのスナップショットに入るので送らない。</summary>
    NotSynced,

    /// <summary>全体を送って、<c>SyncApplied</c> を待っている。このあいだの編集は、待たせておく。</summary>
    Syncing,

    /// <summary>ランタイムと同期している。</summary>
    Synced,

    /// <summary>続けて失敗した。「同期できません」。自動の送り直しを止めている（手動の <see cref="SyncReason.Manual"/> で再開する）。</summary>
    CannotSync,
}

/// <summary>
/// 変更に seq を付けて送り、<c>Ack</c> を待ち、digest で同期のずれを見つけて、全体送り直しをする。
/// <see cref="IRuntimeChannel"/> として <see cref="EditCommandBuilder"/> に渡すと、ドキュメントの命令に <c>epoch</c> と <c>seq</c> を付けて送る。
/// ほかのメッセージは、そのまま通す。ランタイムからのメッセージは、<see cref="IRuntimeChannel.MessageReceived"/> でそのまま渡す。
/// 状態の変更は、チャネルのイベントと同じスレッド（UI スレッド）で起こす。時計は <see cref="TimeProvider"/> で替えられる。
/// </summary>
public sealed class SyncSession : IRuntimeChannel, IConnectSync, IDisposable
{
    private static readonly HashSet<string> DocumentCommands =
    [
        CreateEntity.MessageType, DestroyEntity.MessageType, Reparent.MessageType, AddComponent.MessageType,
        RemoveComponent.MessageType, SetFields.MessageType, Batch.MessageType, DocPatch.MessageType, DocSet.MessageType,
    ];

    private readonly IRuntimeChannel _inner;
    private readonly SceneDocument _scene;
    private readonly SchemaDocument _schema;
    private readonly ISyncDocumentSource? _documents;
    private readonly TimeProvider _time;
    private readonly SyncSessionOptions _options;
    private readonly SynchronizationContext? _context;
    private readonly ITimer _timer;
    private readonly Lock _gate = new();
    private readonly SceneDigestCache _digestCache = new();

    private readonly Queue<(int Seq, DateTimeOffset SentAt, int FrameAtSend)> _unacknowledged = [];
    private readonly List<Envelope> _held = [];
    private readonly Queue<DateTimeOffset> _attempts = [];
    private SyncState _state = SyncState.NotSynced;
    private SyncReason _pendingReason = SyncReason.Connect;
    private int _epoch;
    private int _seq;
    private int _runtimeFrameIndex;
    private int _consecutiveFailures;
    private bool _digestOutstanding;
    private DateTimeOffset _lastDigestAt;
    private bool _disposed;

    /// <param name="context">タイマーの処理を戻す先（UI スレッド）。null のときは、タイマーのスレッドでそのまま行う。</param>
    public SyncSession(
        IRuntimeChannel inner, SceneDocument scene, SchemaDocument schema, ISyncDocumentSource? documents = null,
        TimeProvider? time = null, SyncSessionOptions? options = null, SynchronizationContext? context = null)
    {
        _inner = inner;
        _scene = scene;
        _schema = schema;
        _documents = documents;
        _time = time ?? TimeProvider.System;
        _options = options ?? new SyncSessionOptions();
        _context = context;
        _lastDigestAt = _time.GetUtcNow();
        _inner.Connected += OnInnerConnected;
        _inner.Disconnected += OnInnerDisconnected;
        _inner.MessageReceived += OnMessageReceived;
        _timer = _time.CreateTimer(_ => Post(Tick), null, _options.TickInterval, _options.TickInterval);
    }

    public bool IsConnected => _inner.IsConnected;

    public event Action? Connected;

    public event Action? Disconnected;

    public event Action<Envelope>? MessageReceived;

    /// <summary>接続のときの全体送りが適用されたとき（<see cref="IConnectSync"/>）。</summary>
    public event Action? ConnectSyncApplied;

    /// <summary>接続のときの全体送りが失敗して「同期できません」になったとき（<see cref="IConnectSync"/>）。</summary>
    public event Action<string>? ConnectSyncFailed;

    /// <summary>全体送りが適用されたとき。引数はそのきっかけ。</summary>
    public event Action<SyncReason>? SyncApplied;

    /// <summary>Console に出す警告（digest のずれなど）。</summary>
    public event Action<string>? WarningRaised;

    /// <summary>状態が変わったとき。</summary>
    public event Action<SyncState>? StateChanged;

    public SyncState State
    {
        get
        {
            lock (_gate)
            {
                return _state;
            }
        }
    }

    /// <summary>いまの世代。全体送り直しのたびに 1 つ増える。</summary>
    public int Epoch
    {
        get
        {
            lock (_gate)
            {
                return _epoch;
            }
        }
    }

    /// <summary>いまの世代で、最後に送った seq。</summary>
    public int LastSeq
    {
        get
        {
            lock (_gate)
            {
                return _seq;
            }
        }
    }

    /// <summary>送ってから、まだ <c>Ack</c> が返らない命令の数。</summary>
    public int UnacknowledgedCount
    {
        get
        {
            lock (_gate)
            {
                return _unacknowledged.Count;
            }
        }
    }

    /// <summary>
    /// ランタイムが確認した再生の状態（<c>stopped</c> / <c>playing</c> / <c>paused</c>）。digest の確認は、Stopped のときだけ行う
    /// （<see cref="WriterPolicy.IsDigestCheckAllowed"/>）。<see cref="PlaybackViewModel"/> が <c>PlayStateChanged</c> を受けて更新する。
    /// </summary>
    public string PlayState
    {
        get => _playState;
        set
        {
            if (_playState == value)
            {
                return;
            }
            _playState = value;
            PlayStateChanged?.Invoke(value);
        }
    }

    private string _playState = Playback.PlaybackViewModel.Stopped;

    /// <summary><see cref="PlayState"/> が変わったとき。引数は、新しい状態。設定したスレッドで呼ぶ。</summary>
    public event Action<string>? PlayStateChanged;

    /// <summary>再生中か。<see cref="PlayState"/> の <c>playing</c> かどうか（設定すると <c>playing</c> / <c>stopped</c> にする）。</summary>
    public bool IsPlaying
    {
        get => PlayState == Playback.PlaybackViewModel.Playing;
        set => PlayState = value ? Playback.PlaybackViewModel.Playing : Playback.PlaybackViewModel.Stopped;
    }

    /// <summary>ギズモのドラッグ中は digest を送らない。</summary>
    public bool IsDragging { get; set; }

    /// <summary>
    /// 全体を送り直す。きっかけ（<paramref name="reason"/>）が <see cref="SyncReason.Manual"/> のほかで、続けて失敗しているとき
    /// （<see cref="SyncState.CannotSync"/>）は、何もしない。
    /// </summary>
    public void RequestFullResync(SyncReason reason)
    {
        lock (_gate)
        {
            if (_disposed || !_inner.IsConnected)
            {
                return;
            }
            if (reason == SyncReason.Manual)
            {
                _consecutiveFailures = 0;
                _attempts.Clear();
            }
            else if (_state == SyncState.CannotSync)
            {
                return;
            }
            BeginResync(reason);
        }
    }

    /// <summary>接続のときの全体送り（きっかけ <see cref="SyncReason.Connect"/>）。</summary>
    public void StartConnectSync()
    {
        RequestFullResync(SyncReason.Connect);
    }

    /// <summary>ドキュメントの命令には、epoch と seq を付けて送る。全体送りの途中の命令は待たせる。ほかのメッセージはそのまま送る。</summary>
    public SendResult Send(Envelope envelope)
    {
        if (envelope.Kind != EnvelopeKind.Command || !DocumentCommands.Contains(envelope.Type))
        {
            return _inner.Send(envelope);
        }
        lock (_gate)
        {
            if (!_inner.IsConnected)
            {
                return SendResult.NotConnected;
            }
            switch (_state)
            {
                case SyncState.Syncing:
                    _held.Add(envelope);
                    return SendResult.Sent;
                case SyncState.Synced:
                    return SendStamped(envelope);
                default:
                    // 全体送りのスナップショットに入る（まだ撮っていない）か、同期をあきらめている。
                    return SendResult.Sent;
            }
        }
    }

    /// <summary>時間で起きることを調べる（ack の遅れ、digest の間隔）。タイマーが <see cref="SyncSessionOptions.TickInterval"/> ごとに呼ぶ。</summary>
    public void Tick()
    {
        lock (_gate)
        {
            if (_disposed || !_inner.IsConnected)
            {
                return;
            }
            var now = _time.GetUtcNow();
            if (_state == SyncState.Synced)
            {
                if (_unacknowledged.TryPeek(out var oldest) && now - oldest.SentAt >= _options.AckStallTimeout
                    && _runtimeFrameIndex > oldest.FrameAtSend)
                {
                    // 心拍は進んでいるのに、反映が進まない。
                    Warn($"ランタイムが seq {oldest.Seq} を適用しない。全体を送り直す");
                    FailAndResync(SyncReason.AckStall);
                    return;
                }
                if (WriterPolicy.IsDigestCheckAllowed(PlayState) && !IsDragging && !_digestOutstanding && now - _lastDigestAt >= _options.DigestInterval)
                {
                    SendDigestCheck();
                }
            }
        }
    }

    public void Dispose()
    {
        lock (_gate)
        {
            if (_disposed)
            {
                return;
            }
            _disposed = true;
        }
        _timer.Dispose();
        _inner.Connected -= OnInnerConnected;
        _inner.Disconnected -= OnInnerDisconnected;
        _inner.MessageReceived -= OnMessageReceived;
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

    private void OnInnerConnected()
    {
        Connected?.Invoke();
    }

    private void OnInnerDisconnected()
    {
        lock (_gate)
        {
            _epoch = 0;
            _seq = 0;
            _unacknowledged.Clear();
            _held.Clear();
            _digestOutstanding = false;
            _consecutiveFailures = 0;
            _attempts.Clear();
            _runtimeFrameIndex = 0;
            SetState(SyncState.NotSynced);
        }
        Disconnected?.Invoke();
    }

    private void OnMessageReceived(Envelope envelope)
    {
        try
        {
            switch (envelope.Type)
            {
                case Ack.MessageType:
                    OnAck(envelope.ReadBody<Ack>());
                    break;
                case NeedResync.MessageType:
                    OnNeedResync(envelope.ReadBody<NeedResync>());
                    break;
                case DigestResult.MessageType:
                    OnDigestResult(envelope.ReadBody<DigestResult>());
                    break;
                case Protocol.SyncApplied.MessageType:
                    OnSyncApplied(envelope.ReadBody<Protocol.SyncApplied>());
                    break;
                case SyncFailed.MessageType:
                    OnSyncFailed(envelope.ReadBody<SyncFailed>());
                    break;
                case Heartbeat.MessageType:
                    lock (_gate)
                    {
                        _runtimeFrameIndex = Math.Max(_runtimeFrameIndex, envelope.ReadBody<Heartbeat>().FrameIndex);
                    }
                    break;
            }
        }
        catch (System.Text.Json.JsonException)
        {
            Warn($"{envelope.Type} を読めない。無視する");
        }
        MessageReceived?.Invoke(envelope);
    }

    private void OnAck(Ack ack)
    {
        lock (_gate)
        {
            if (ack.Epoch != _epoch || _state != SyncState.Synced)
            {
                return;
            }
            _runtimeFrameIndex = Math.Max(_runtimeFrameIndex, ack.FrameIndex);
            while (_unacknowledged.TryPeek(out var oldest) && oldest.Seq <= ack.Applied)
            {
                _unacknowledged.Dequeue();
            }
            if (ack.Rejected.Count > 0)
            {
                Warn($"ランタイムが命令を断った（{string.Join(", ", ack.Rejected.Select(item => $"seq {item.Seq}: {item.Code}"))}）。全体を送り直す");
                FailAndResync(SyncReason.Rejected);
            }
        }
    }

    private void OnNeedResync(NeedResync message)
    {
        lock (_gate)
        {
            if (message.Epoch != _epoch || _state != SyncState.Synced)
            {
                return;
            }
            Warn($"ランタイムが全体送り直しを求めた（{message.Reason}）");
            FailAndResync(message.Reason switch
            {
                ResyncReason.Rejected => SyncReason.Rejected,
                ResyncReason.InternalError => SyncReason.AckStall,
                ResyncReason.SeqGap => SyncReason.SeqGap,
                // プロトコルの SyncReason に epoch のずれは無い。epoch が合わないのは、命令の並びが
                // つながらなくなったことなので、SeqGap として全体を送り直す（既定の分岐に任せず、ここで決める）。
                ResyncReason.EpochStale => SyncReason.SeqGap,
                _ => SyncReason.SeqGap,
            });
        }
    }

    private void OnDigestResult(DigestResult result)
    {
        lock (_gate)
        {
            if (result.Epoch != _epoch || _state != SyncState.Synced)
            {
                return;
            }
            _digestOutstanding = false;
            if (result.Match)
            {
                _consecutiveFailures = 0;
                return;
            }
            Warn($"エディタとランタイムのシーンがずれている（seq {result.Seq}、エンティティ数 {result.EntityCount}）。全体を送り直す");
            FailAndResync(SyncReason.DigestMismatch);
        }
    }

    private void OnSyncApplied(Protocol.SyncApplied message)
    {
        SyncReason reason;
        lock (_gate)
        {
            if (message.Epoch != _epoch || _state != SyncState.Syncing)
            {
                return;
            }
            reason = _pendingReason;
            SetState(SyncState.Synced);
            // 送信待ちの編集を、新しい世代の seq 1 から流す。そのあとに digest を確かめる（全体送り直しの直後）。
            var held = _held.ToArray();
            _held.Clear();
            foreach (var envelope in held)
            {
                SendStamped(envelope);
            }
            _lastDigestAt = _time.GetUtcNow();
            if (WriterPolicy.IsDigestCheckAllowed(PlayState))
            {
                SendDigestCheck();
            }
        }
        SyncApplied?.Invoke(reason);
        if (reason == SyncReason.Connect)
        {
            ConnectSyncApplied?.Invoke();
        }
    }

    private void OnSyncFailed(SyncFailed message)
    {
        lock (_gate)
        {
            if (message.Epoch != _epoch || _state != SyncState.Syncing)
            {
                return;
            }
            Warn($"ランタイムが全体送りを断った（{message.Code}: {message.Detail}）");
            FailAndResync(_pendingReason);
        }
    }

    // 呼ぶときは _gate を持っている。ずれや失敗を数え、続けて失敗していなければ全体を送り直す。
    private void FailAndResync(SyncReason reason)
    {
        _consecutiveFailures++;
        var now = _time.GetUtcNow();
        while (_attempts.TryPeek(out var oldest) && now - oldest >= _options.AttemptWindow)
        {
            _attempts.Dequeue();
        }
        // 今回の送り直しを入れて、窓の中の数が上限に届いたら止める（連続の失敗か、60 秒以内の回数）。
        if (_consecutiveFailures >= _options.MaxAutomaticAttempts || _attempts.Count + 1 >= _options.MaxAutomaticAttempts)
        {
            GiveUp(reason);
            return;
        }
        _attempts.Enqueue(now);
        BeginResync(reason);
    }

    private void GiveUp(SyncReason reason)
    {
        _held.Clear();
        _unacknowledged.Clear();
        _digestOutstanding = false;
        var wasConnect = _pendingReason == SyncReason.Connect;
        SetState(SyncState.CannotSync);
        const string Message = "同期できません。Runtime を再起動してください";
        Warn(Message);
        if (wasConnect)
        {
            ConnectSyncFailed?.Invoke(Message);
        }
    }

    // 呼ぶときは _gate を持っている。
    private void BeginResync(SyncReason reason)
    {
        // この時点より前の編集は、スナップショットに入る。古い世代の待ちは捨てる。
        _held.Clear();
        _unacknowledged.Clear();
        _digestOutstanding = false;
        _epoch++;
        _seq = 0;
        _pendingReason = reason;

        string sceneYaml;
        var references = new List<(string Kind, string Guid)>();
        SceneDigestValue digest;
        try
        {
            sceneYaml = SceneYaml.Write(_scene, _schema);
            digest = SceneDigest.Compute(_scene, _schema, _documents, references, _digestCache);
        }
        catch (SceneYamlException exception)
        {
            Warn($"シーンを送れる形にできない: {exception.Message}");
            GiveUp(reason);
            return;
        }

        SetState(SyncState.Syncing);
        _inner.Send(Envelope.Create(EnvelopeKind.Command, SyncBegin.MessageType, new SyncBegin
        {
            Epoch = _epoch,
            Reason = reason,
            EntityCount = _scene.EntityCount,
        }));
        foreach (var (kind, guid) in references)
        {
            if (_documents?.GetYaml(kind, guid) is { } yaml)
            {
                _inner.Send(Envelope.Create(EnvelopeKind.Command, SyncDoc.MessageType, new SyncDoc
                {
                    Epoch = _epoch,
                    Guid = guid,
                    Kind = kind,
                    Yaml = yaml,
                }));
            }
        }
        foreach (var (kind, guid) in _documents?.GetExtraDocuments() ?? [])
        {
            if (_documents?.GetYaml(kind, guid) is { } yaml)
            {
                _inner.Send(Envelope.Create(EnvelopeKind.Command, SyncDoc.MessageType, new SyncDoc
                {
                    Epoch = _epoch,
                    Guid = guid,
                    Kind = kind,
                    Yaml = yaml,
                }));
            }
        }
        var index = 0;
        foreach (var chunk in SplitIntoChunks(sceneYaml, _options.ChunkBytes))
        {
            _inner.Send(Envelope.Create(EnvelopeKind.Command, SyncChunk.MessageType, new SyncChunk
            {
                Epoch = _epoch,
                Index = index++,
                Yaml = chunk,
            }));
        }
        _inner.Send(Envelope.Create(EnvelopeKind.Command, SyncEnd.MessageType, new SyncEnd
        {
            Epoch = _epoch,
            EntityCount = (int)digest.EntityCount,
            Digest = digest.ValueAsInt64,
        }));
    }

    // 呼ぶときは _gate を持っている。
    private SendResult SendStamped(Envelope envelope)
    {
        _seq++;
        var result = _inner.Send(envelope with { Epoch = _epoch, Seq = _seq });
        _unacknowledged.Enqueue((_seq, _time.GetUtcNow(), _runtimeFrameIndex));
        return result;
    }

    // 呼ぶときは _gate を持っている。
    private void SendDigestCheck()
    {
        SceneDigestValue digest;
        try
        {
            digest = SceneDigest.Compute(_scene, _schema, _documents, cache: _digestCache);
        }
        catch (InvalidOperationException exception)
        {
            Warn($"digest を計算できない: {exception.Message}");
            return;
        }
        _lastDigestAt = _time.GetUtcNow();
        _digestOutstanding = true;
        _inner.Send(Envelope.Create(EnvelopeKind.Command, DigestCheck.MessageType, new DigestCheck
        {
            Epoch = _epoch,
            Seq = _seq,
            EntityCount = (int)digest.EntityCount,
            Digest = digest.ValueAsInt64,
        }));
    }

    private void SetState(SyncState state)
    {
        if (_state == state)
        {
            return;
        }
        _state = state;
        StateChanged?.Invoke(state);
    }

    private void Warn(string message)
    {
        WarningRaised?.Invoke(message);
    }

    /// <summary>
    /// シーンの YAML を、ドキュメントの切れ目（<c>--- !u!</c> で始まる行）で、<paramref name="chunkBytes"/> 程度に分ける。
    /// つなぐと元の YAML になり、順は変えない（親が子より先）。
    /// </summary>
    public static IEnumerable<string> SplitIntoChunks(string yaml, int chunkBytes)
    {
        const string Marker = "--- !u!";
        var starts = new List<int>();
        for (var position = yaml.IndexOf(Marker, StringComparison.Ordinal); position >= 0;
             position = yaml.IndexOf(Marker, position + 1, StringComparison.Ordinal))
        {
            if (position == 0 || yaml[position - 1] == '\n')
            {
                starts.Add(position);
            }
        }
        if (starts.Count == 0)
        {
            yield return yaml;
            yield break;
        }

        var builder = new StringBuilder();
        var size = 0;
        // ヘッダ（%YAML、%TAG）は、最初のドキュメントと同じ片に入れる。
        var from = 0;
        for (var index = 0; index < starts.Count; index++)
        {
            var to = index + 1 < starts.Count ? starts[index + 1] : yaml.Length;
            var piece = yaml[from..to];
            from = to;
            builder.Append(piece);
            size += Encoding.UTF8.GetByteCount(piece);
            if (size >= chunkBytes && index + 1 < starts.Count)
            {
                yield return builder.ToString();
                builder.Clear();
                size = 0;
            }
        }
        if (builder.Length > 0)
        {
            yield return builder.ToString();
        }
    }
}
