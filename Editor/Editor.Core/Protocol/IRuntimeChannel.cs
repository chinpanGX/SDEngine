namespace SDEngine.Editor.Core.Protocol;

/// <summary>
/// ランタイムへの送信の窓口。ViewModel はこの窓口だけを受け取り、<see cref="RuntimeListener"/> を直接は持たない
/// （テストでは偽物に替える）。イベントは、<see cref="RuntimeListener"/> と同じく UI スレッドに戻して呼ぶ。
/// </summary>
public interface IRuntimeChannel
{
    bool IsConnected { get; }

    /// <summary>接続が確立したとき。</summary>
    event Action? Connected;

    /// <summary>接続が閉じたとき。</summary>
    event Action? Disconnected;

    event Action<Envelope>? MessageReceived;

    SendResult Send(Envelope envelope);
}
