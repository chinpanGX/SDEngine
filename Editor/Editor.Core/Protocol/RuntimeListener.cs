using System.Collections.Concurrent;
using System.Net;
using System.Net.Sockets;
using SDEngine.Editor.Core.Connection;

namespace SDEngine.Editor.Core.Protocol;

public enum SendResult
{
    Sent,
    NotConnected,
    QueueFull,
}

/// <summary>
/// エディタが 127.0.0.1 で待ち受け、ランタイムからの接続を 1 本だけ受ける（Q-EDT-13）。
/// 送受信は通信専用のスレッドで行い、受けたメッセージとイベントは、作ったときの <see cref="SynchronizationContext"/>
/// （UI スレッド）に戻して渡す（Q-EDT-03）。<c>Editor.Core</c> は WPF の <c>Dispatcher</c> を直接使わない。
/// 2 本目の接続は、<c>HelloReject</c> を送らずに閉じる（D-EDT-16）。
/// <see cref="HandshakeValidator"/> を渡したときは、接続の最初の <c>Hello</c> を照合し、
/// 合えば <c>HelloAck</c> を返し、合わなければ <c>HelloReject</c> を送って閉じる（FR-EDT-16）。
/// </summary>
public sealed class RuntimeListener : IDisposable
{
    // 暫定値（案）。測った値を記録し、最後の人の確認で決める（21_通信と同期 3.4 節）。
    public const int MaxSendQueueMessages = 10000;
    public const long MaxSendQueueBytes = 64L * 1024 * 1024;

    private readonly TcpListener _listener;
    private readonly SynchronizationContext? _context;
    private readonly HandshakeValidator? _handshake;
    private readonly Lock _gate = new();
    private readonly Lock _handshakeGate = new();
    private Thread? _acceptThread;
    private Connection? _active;
    private bool _disposed;

    /// <param name="port">0 なら OS が空いているポートを割り当てる。</param>
    /// <param name="context">イベントを戻す先。null のときは、作ったスレッドの <see cref="SynchronizationContext.Current"/>。
    /// それも無ければ、通信のスレッドでそのまま呼ぶ。</param>
    /// <param name="handshake">接続の最初の <c>Hello</c> を照合するもの。null のときは照合しない。</param>
    public RuntimeListener(int port = 0, SynchronizationContext? context = null, HandshakeValidator? handshake = null)
    {
        _handshake = handshake;
        _context = context ?? SynchronizationContext.Current;
        _listener = new TcpListener(IPAddress.Loopback, port);
    }

    public int Port => ((IPEndPoint)_listener.LocalEndpoint).Port;

    public bool IsConnected
    {
        get
        {
            lock (_gate)
            {
                return _active is not null;
            }
        }
    }

    /// <summary>接続が確立したとき。</summary>
    public event Action? Connected;

    /// <summary>接続が閉じたとき（相手が閉じた、形が壊れた、<see cref="Dispose"/>）。</summary>
    public event Action? Disconnected;

    public event Action<Envelope>? MessageReceived;

    /// <summary>フレームやメッセージが壊れて、接続を閉じたとき。引数は理由。</summary>
    public event Action<string>? ProtocolError;

    /// <summary>
    /// <c>Hello</c> が合わずに断ったとき（<c>HelloReject</c> を送って、接続を閉じる）。引数は code と、利用者に見せる説明。
    /// 理由の表示は、このイベントを受けた側が行う（FR-EDT-13、FR-EDT-15）。
    /// </summary>
    public event Action<HelloRejectCode, string>? HandshakeRejected;

    public void Start()
    {
        _listener.Start();
        _acceptThread = new Thread(AcceptLoop) { Name = "SD RuntimeListener accept", IsBackground = true };
        _acceptThread.Start();
    }

    public SendResult Send(Envelope envelope)
    {
        Connection? connection;
        lock (_gate)
        {
            connection = _active;
        }
        return connection is null ? SendResult.NotConnected : connection.Enqueue(FrameWriter.Encode(envelope.ToJson()));
    }

    public void Dispose()
    {
        Connection? connection;
        lock (_gate)
        {
            if (_disposed)
            {
                return;
            }
            _disposed = true;
            connection = _active;
        }
        _listener.Stop();
        connection?.Close();
        _acceptThread?.Join();
    }

    private bool IsDisposed
    {
        get
        {
            lock (_gate)
            {
                return _disposed;
            }
        }
    }

    private void Raise(Action action)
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

    private void AcceptLoop()
    {
        while (true)
        {
            TcpClient client;
            try
            {
                client = _listener.AcceptTcpClient();
            }
            catch (Exception exception) when (exception is SocketException or ObjectDisposedException
                or InvalidOperationException or OperationCanceledException or NullReferenceException)
            {
                // Dispose が Stop() で待ち受けを閉じると、Accept は、中断（SocketException）、破棄済み、
                // Not listening（InvalidOperationException。Stop() が次の Accept より先に済んだとき）のどれかで抜ける。
                // Stop() と Accept が競合すると、TcpListener の内部で NullReferenceException になることもある。
                // 止めるよう頼まれたあとなら、静かに抜ける。そうでなければ握りつぶさず、既存のエラーの流れに出す。
                if (!IsDisposed)
                {
                    var message = $"待ち受けが止まった: {exception.Message}";
                    Raise(() => ProtocolError?.Invoke(message));
                }
                return;
            }
            catch (InvalidOperationException)
            {
                // 受け付けを始める前に Dispose された（Stop 済みで、待ち受けていない）。
                return;
            }

            client.NoDelay = true;
            Connection? connection = null;
            lock (_gate)
            {
                if (_active is null && !_disposed)
                {
                    connection = new Connection(this, client);
                    _active = connection;
                }
            }
            if (connection is null)
            {
                client.Close();
                continue;
            }
            Raise(() => Connected?.Invoke());
            connection.Start();
        }
    }

    private void OnConnectionEnded(Connection connection)
    {
        lock (_gate)
        {
            if (_active == connection)
            {
                _active = null;
            }
        }
        Raise(() => Disconnected?.Invoke());
    }

    private sealed class Connection
    {
        private readonly RuntimeListener _owner;
        private readonly TcpClient _client;
        private readonly BlockingCollection<byte[]> _sendQueue = new(MaxSendQueueMessages);
        private long _pendingBytes;
        private int _closed;
        private int _closing;
        private bool _helloSeen;

        public Connection(RuntimeListener owner, TcpClient client)
        {
            _owner = owner;
            _client = client;
        }

        public void Start()
        {
            new Thread(ReadLoop) { Name = "SD RuntimeListener read", IsBackground = true }.Start();
            new Thread(WriteLoop) { Name = "SD RuntimeListener write", IsBackground = true }.Start();
        }

        public SendResult Enqueue(byte[] frame)
        {
            if (Volatile.Read(ref _closed) != 0 || Volatile.Read(ref _closing) != 0)
            {
                return SendResult.NotConnected;
            }
            if (Interlocked.Add(ref _pendingBytes, frame.Length) > MaxSendQueueBytes
                || !_sendQueue.TryAdd(frame))
            {
                Interlocked.Add(ref _pendingBytes, -frame.Length);
                return SendResult.QueueFull;
            }
            return SendResult.Sent;
        }

        public void Close()
        {
            if (Interlocked.Exchange(ref _closed, 1) != 0)
            {
                return;
            }
            _sendQueue.CompleteAdding();
            _client.Close();
        }

        /// <summary>キューに入れた分を送り終えてから閉じる（<c>HelloReject</c> を相手に届けるため）。</summary>
        private void CloseAfterFlush()
        {
            Volatile.Write(ref _closing, 1);
            _sendQueue.CompleteAdding();
        }

        // 最初のメッセージを照合する。続けてよいときだけ true。
        private bool Handshake(Envelope envelope)
        {
            var validator = _owner._handshake;
            if (validator is null || _helloSeen)
            {
                return true;
            }
            _helloSeen = true;

            HandshakeResult result;
            if (envelope.Type != Hello.MessageType)
            {
                // 最初が Hello でない相手は、プロトコルが違う。
                result = HandshakeResult.ProtocolMismatch;
            }
            else
            {
                var hello = envelope.ReadBody<Hello>();
                lock (_owner._handshakeGate)
                {
                    result = validator.Validate(hello);
                }
            }

            if (result == HandshakeResult.Accepted)
            {
                var ack = Envelope.Create(EnvelopeKind.Event, HelloAck.MessageType, new HelloAck());
                Enqueue(FrameWriter.Encode(ack.ToJson()));
                return true;
            }

            var reject = HandshakeValidator.ToHelloReject(result);
            var rejectEnvelope = Envelope.Create(EnvelopeKind.Event, HelloReject.MessageType, reject);
            Enqueue(FrameWriter.Encode(rejectEnvelope.ToJson()));
            CloseAfterFlush();
            _owner.Raise(() => _owner.HandshakeRejected?.Invoke(reject.Code, reject.Message));
            return false;
        }

        private void ReadLoop()
        {
            try
            {
                var reader = new FrameReader();
                var stream = _client.GetStream();
                var buffer = new byte[64 * 1024];
                while (true)
                {
                    var count = stream.Read(buffer, 0, buffer.Length);
                    if (count == 0)
                    {
                        break;
                    }
                    foreach (var frame in reader.Feed(buffer.AsSpan(0, count)))
                    {
                        var envelope = Envelope.Parse(frame);
                        if (!Handshake(envelope))
                        {
                            // 断った。HelloReject を送り終えるまで、閉じるのは書き込みのスレッドに任せる。
                            return;
                        }
                        _owner.Raise(() => _owner.MessageReceived?.Invoke(envelope));
                    }
                }
            }
            catch (ProtocolException exception)
            {
                // 壊れた JSON は例外を外に出さず、理由を知らせて接続を閉じる。
                _owner.Raise(() => _owner.ProtocolError?.Invoke(exception.Message));
            }
            catch (Exception exception) when (exception is IOException or SocketException or ObjectDisposedException)
            {
                // 相手が切った、またはこちらが閉じた。
            }
            finally
            {
                if (Volatile.Read(ref _closing) == 0)
                {
                    Close();
                }
                _owner.OnConnectionEnded(this);
            }
        }

        private void WriteLoop()
        {
            try
            {
                var stream = _client.GetStream();
                foreach (var frame in _sendQueue.GetConsumingEnumerable())
                {
                    stream.Write(frame, 0, frame.Length);
                    Interlocked.Add(ref _pendingBytes, -frame.Length);
                }
                if (Volatile.Read(ref _closing) != 0)
                {
                    // 送り終えた。相手が読み切れるよう、送る側を畳んでから閉じる。
                    try
                    {
                        _client.Client.Shutdown(SocketShutdown.Send);
                    }
                    catch (SocketException)
                    {
                    }
                    Close();
                }
            }
            catch (Exception exception) when (exception is IOException or SocketException or ObjectDisposedException
                or InvalidOperationException)
            {
                Close();
            }
        }
    }
}
