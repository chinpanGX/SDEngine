namespace SDEngine.Editor.Core.Protocol;

/// <summary>
/// <see cref="RuntimeListener"/>（<c>sealed</c> で変えない）を包んで、<see cref="IRuntimeChannel"/> として渡すだけのもの。
/// </summary>
public sealed class RuntimeListenerChannel : IRuntimeChannel, IDisposable
{
    private readonly RuntimeListener _listener;

    public RuntimeListenerChannel(RuntimeListener listener)
    {
        _listener = listener;
        _listener.Connected += OnConnected;
        _listener.Disconnected += OnDisconnected;
        _listener.MessageReceived += OnMessageReceived;
    }

    public bool IsConnected => _listener.IsConnected;

    public event Action? Connected;

    public event Action? Disconnected;

    public event Action<Envelope>? MessageReceived;

    public SendResult Send(Envelope envelope)
    {
        return _listener.Send(envelope);
    }

    /// <summary>購読を外す。包んだ <see cref="RuntimeListener"/> は閉じない（持ち主が閉じる）。</summary>
    public void Dispose()
    {
        _listener.Connected -= OnConnected;
        _listener.Disconnected -= OnDisconnected;
        _listener.MessageReceived -= OnMessageReceived;
    }

    private void OnConnected()
    {
        Connected?.Invoke();
    }

    private void OnDisconnected()
    {
        Disconnected?.Invoke();
    }

    private void OnMessageReceived(Envelope envelope)
    {
        MessageReceived?.Invoke(envelope);
    }
}
