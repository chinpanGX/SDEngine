using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Core.Logging;

/// <summary>
/// <see cref="RuntimeEventRouter"/> の <c>LogBatch</c> の受け手（FR-EDT-12）。束の中のログを、届いた順に
/// <see cref="LogStore"/> に足す。シェーダのエラー（カテゴリ <c>Shader</c> と <c>asset</c>）も、そのまま入る。
/// </summary>
public sealed class LogBatchHandler
{
    private readonly LogStore _store;

    public LogBatchHandler(LogStore store)
    {
        _store = store;
    }

    /// <summary><c>LogBatch</c> の受け手として、<paramref name="router"/> に登録する。</summary>
    public void Attach(RuntimeEventRouter router)
    {
        router.Register<LogBatch>(Handle);
    }

    public void Handle(LogBatch batch)
    {
        foreach (var entry in batch.Entries)
        {
            _store.Add(new LogEntry(
                LogEntry.ParseLevel(entry.Level),
                ToTime(entry.Time),
                entry.Category,
                entry.Message,
                entry.File,
                entry.Line,
                entry.Asset));
        }
    }

    // 範囲外の値（壊れたメッセージ）で例外にせず、UNIX 時刻の 0 にする。
    private static DateTimeOffset ToTime(long unixMilliseconds)
    {
        return unixMilliseconds is >= -62135596800000 and <= 253402300799999
            ? DateTimeOffset.FromUnixTimeMilliseconds(unixMilliseconds)
            : DateTimeOffset.UnixEpoch;
    }
}
