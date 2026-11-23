using SDEngine.Editor.Core.Protocol;

namespace SDEngine.Editor.Tests.Fakes;

/// <summary>ランタイムへの送信の窓口の偽物。送ったメッセージを覚える。</summary>
public sealed class FakeRuntimeChannel(bool connected = false) : IRuntimeChannel
{
    private readonly List<Envelope> _sent = [];

    public bool IsConnected { get; private set; } = connected;

    public event Action? Connected;

    public event Action? Disconnected;

    public event Action<Envelope>? MessageReceived;

    public IReadOnlyList<Envelope> SentEnvelopes => _sent;

    /// <summary>送った記録を空にする。</summary>
    public void Clear() => _sent.Clear();

    public SendResult Send(Envelope envelope)
    {
        if (!IsConnected)
        {
            return SendResult.NotConnected;
        }
        _sent.Add(envelope);
        return SendResult.Sent;
    }

    public void RaiseConnected()
    {
        IsConnected = true;
        Connected?.Invoke();
    }

    public void RaiseDisconnected()
    {
        IsConnected = false;
        Disconnected?.Invoke();
    }

    public void RaiseMessage(Envelope envelope)
    {
        MessageReceived?.Invoke(envelope);
    }

    /// <summary>送った中の、型 <typeparamref name="T"/> のメッセージを、送った順に返す。型名は <c>MessageType</c> 定数で決まる。</summary>
    public IReadOnlyList<T> Sent<T>()
    {
        var type = (string)(typeof(T).GetField("MessageType")?.GetRawConstantValue()
            ?? throw new InvalidOperationException($"{typeof(T).Name} に MessageType が無い"));
        return _sent.Where(envelope => envelope.Type == type).Select(envelope => envelope.ReadBody<T>()).ToList();
    }

    public T LastSent<T>()
    {
        var all = Sent<T>();
        return all.Count > 0 ? all[^1] : throw new InvalidOperationException($"{typeof(T).Name} は送られていない");
    }
}
