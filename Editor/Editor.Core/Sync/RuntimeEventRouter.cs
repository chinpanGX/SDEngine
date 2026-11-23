using System.Text.Json;
using SDEngine.Editor.Core.Protocol;

namespace SDEngine.Editor.Core.Sync;

/// <summary>
/// ランタイムからのイベント（<c>evt</c>）と応答（<c>rsp</c>）を、種類（<c>type</c>）ごとの受け手に渡す（FR-EDT-03）。
/// 受け手は、ログ（FR-EDT-12）、統計（<see cref="StatsHandler"/>）、ピッキング（FR-SV-04）、ギズモ（FR-SV-05）などが
/// <see cref="Register{T}(Action{T})"/> で足す。
/// <see cref="IRuntimeChannel.MessageReceived"/> がすでに UI スレッドで呼ぶので、このクラスはスレッドを切り替えない
/// （受け手は UI スレッドで呼ばれる）。受け手が無い種類は、数えて無視する（未知の <c>evt</c> と同じ。N-21-01）。
/// </summary>
public sealed class RuntimeEventRouter : IDisposable
{
    private readonly IRuntimeChannel _channel;
    private readonly Dictionary<string, Action<Envelope>> _receivers = [];

    public RuntimeEventRouter(IRuntimeChannel channel)
    {
        _channel = channel;
        _channel.MessageReceived += OnMessageReceived;
    }

    /// <summary>受け手が無くて無視したメッセージの数。</summary>
    public int UnhandledCount { get; private set; }

    /// <summary>本文を読めなくて捨てたメッセージの数（値の型が合わない）。</summary>
    public int MalformedCount { get; private set; }

    /// <summary>
    /// 種類 <typeparamref name="T"/>（生成されたメッセージの型）の受け手を足す。1 つの種類の受け手は 1 つだけ。
    /// </summary>
    /// <exception cref="InvalidOperationException">同じ種類の受け手がすでにある。</exception>
    public void Register<T>(Action<T> receiver)
        where T : class
    {
        Register<T>((message, _) => receiver(message));
    }

    /// <summary>応答の <c>corr</c> を見たい受け手のために、元の <see cref="Envelope"/> も渡す。</summary>
    /// <exception cref="InvalidOperationException">同じ種類の受け手がすでにある。</exception>
    public void Register<T>(Action<T, Envelope> receiver)
        where T : class
    {
        var type = (string?)typeof(T).GetField("MessageType")?.GetRawConstantValue()
            ?? throw new InvalidOperationException($"{typeof(T).Name} に MessageType が無い");
        if (_receivers.ContainsKey(type))
        {
            throw new InvalidOperationException($"{type} の受け手はすでにある");
        }
        _receivers[type] = envelope =>
        {
            T message;
            try
            {
                message = envelope.ReadBody<T>();
            }
            catch (JsonException)
            {
                MalformedCount++;
                return;
            }
            receiver(message, envelope);
        };
    }

    public void Dispose()
    {
        _channel.MessageReceived -= OnMessageReceived;
    }

    private void OnMessageReceived(Envelope envelope)
    {
        // ランタイムからエディタへ届くのは、イベントと応答だけ（R → E の問い合わせは作らない。notes C §3.1）。
        if (envelope.Kind is EnvelopeKind.Event or EnvelopeKind.Response && _receivers.TryGetValue(envelope.Type, out var receiver))
        {
            receiver(envelope);
            return;
        }
        UnhandledCount++;
    }
}
