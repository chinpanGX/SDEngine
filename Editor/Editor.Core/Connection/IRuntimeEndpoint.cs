using SDEngine.Editor.Core.Protocol;

namespace SDEngine.Editor.Core.Connection;

/// <summary>
/// ランタイムの待ち受けの窓口。<see cref="IRuntimeChannel"/> に、待ち受けの開始と割り当てられたポート、
/// 接続の断り（FR-EDT-16）を足したもの。<see cref="RuntimeConnectionManager"/> はこの窓口だけを持ち、
/// <see cref="RuntimeListener"/> を直接は持たない（テストでは偽物に替える）。
/// </summary>
public interface IRuntimeEndpoint : IRuntimeChannel, IDisposable
{
    /// <summary>待ち受けているポート。<see cref="Start"/> のあとで使える。</summary>
    int Port { get; }

    /// <summary>待ち受けを始める。</summary>
    void Start();

    /// <summary><c>Hello</c> が合わずに断ったとき。引数は code と、利用者に見せる説明。</summary>
    event Action<HelloRejectCode, string>? HandshakeRejected;
}

/// <summary><see cref="RuntimeListener"/>（<c>sealed</c> で変えない）を <see cref="IRuntimeEndpoint"/> として渡すもの。閉じるときは、包んだものも閉じる。</summary>
public sealed class RuntimeListenerEndpoint : IRuntimeEndpoint
{
    private readonly RuntimeListener _listener;

    public RuntimeListenerEndpoint(RuntimeListener listener)
    {
        _listener = listener;
        _listener.Connected += OnConnected;
        _listener.Disconnected += OnDisconnected;
        _listener.MessageReceived += OnMessageReceived;
        _listener.HandshakeRejected += OnHandshakeRejected;
    }

    public int Port => _listener.Port;

    public bool IsConnected => _listener.IsConnected;

    public event Action? Connected;

    public event Action? Disconnected;

    public event Action<Envelope>? MessageReceived;

    public event Action<HelloRejectCode, string>? HandshakeRejected;

    public void Start() => _listener.Start();

    public SendResult Send(Envelope envelope) => _listener.Send(envelope);

    public void Dispose()
    {
        _listener.Connected -= OnConnected;
        _listener.Disconnected -= OnDisconnected;
        _listener.MessageReceived -= OnMessageReceived;
        _listener.HandshakeRejected -= OnHandshakeRejected;
        _listener.Dispose();
    }

    private void OnConnected() => Connected?.Invoke();

    private void OnDisconnected() => Disconnected?.Invoke();

    private void OnMessageReceived(Envelope envelope) => MessageReceived?.Invoke(envelope);

    private void OnHandshakeRejected(HelloRejectCode code, string message) => HandshakeRejected?.Invoke(code, message);
}
