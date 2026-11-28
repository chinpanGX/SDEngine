namespace SDEngine.Editor.Core.Logging;

/// <summary>
/// ログの置き場。ランタイムから届いた <c>LogBatch</c>（<see cref="LogBatchHandler"/> が足す）と、
/// エディタ自身の警告（<see cref="AddEditorEntry"/>。レイアウトが読めない、digest のずれなど）を、
/// 足した順に持つ。件数の上限は置かない（Console の一覧と同じ扱い）。
/// UI スレッドから使う（<c>RuntimeEventRouter</c> が UI スレッドで呼ぶ）。
/// Console の一覧は <see cref="EntryAdded"/> で受けて、自分の一覧に足す。
/// </summary>
public sealed class LogStore
{
    private readonly List<LogEntry> _entries = [];
    private readonly TimeProvider _time;

    /// <param name="time">エディタ自身のログに付ける時刻の元。省略すると <see cref="TimeProvider.System"/>。</param>
    public LogStore(TimeProvider? time = null)
    {
        _time = time ?? TimeProvider.System;
    }

    /// <summary>足した順のログ。</summary>
    public IReadOnlyList<LogEntry> Entries => _entries;

    /// <summary>一番新しいログ。まだ無いとき null。ステータスバーの左に出す。</summary>
    public LogEntry? Latest { get; private set; }

    /// <summary>ログを足した。<see cref="Latest"/> は、このときにはもう新しい値。</summary>
    public event Action<LogEntry>? EntryAdded;

    public void Add(LogEntry entry)
    {
        _entries.Add(entry);
        Latest = entry;
        EntryAdded?.Invoke(entry);
    }

    /// <summary>エディタ自身のログを、カテゴリ <see cref="LogEntry.EditorCategory"/> で足す。</summary>
    public void AddEditorEntry(LogLevel level, string message)
    {
        Add(new LogEntry(level, _time.GetUtcNow(), LogEntry.EditorCategory, message));
    }
}
