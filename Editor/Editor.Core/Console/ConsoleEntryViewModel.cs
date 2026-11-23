using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Logging;

namespace SDEngine.Editor.Core.Console;

/// <summary>Console の一覧の 1 行（FR-CON-01）。</summary>
public sealed class ConsoleEntryViewModel : ObservableObject
{
    private int _count = 1;

    public ConsoleEntryViewModel(LogEntry entry)
    {
        Entry = entry;
        Level = entry.Level;
        Message = entry.Message;
        TimeText = entry.Time.ToLocalTime().ToString("HH:mm:ss");
        var end = Message.IndexOfAny(['\r', '\n']);
        FirstLine = end < 0 ? Message : Message[..end];
    }

    /// <summary>元のログ（カテゴリ、ファイル、行など。詳細や、後の機能が使う）。</summary>
    public LogEntry Entry { get; }

    public LogLevel Level { get; }

    /// <summary>時刻。S-06 の <c>12:01:03</c> の形（ローカル時刻）。</summary>
    public string TimeText { get; }

    /// <summary>一覧に出す 1 行目。</summary>
    public string FirstLine { get; }

    /// <summary>全文。</summary>
    public string Message { get; }

    /// <summary>Collapse のときの回数。Collapse していないときは 1。</summary>
    public int Count
    {
        get => _count;
        internal set => SetProperty(ref _count, value);
    }
}
