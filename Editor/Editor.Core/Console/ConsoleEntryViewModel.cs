using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Logging;

namespace SDEngine.Editor.Core.Console;

/// <summary>Console の一覧の 1 行。</summary>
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

    /// <summary>時刻。<c>12:01:03</c> の形（ローカル時刻）。</summary>
    public string TimeText { get; }

    /// <summary>一覧に出す 1 行目。</summary>
    public string FirstLine { get; }

    /// <summary>全文。</summary>
    public string Message { get; }

    /// <summary>スクリプトのビルドエラーの行か。ビルドエラーの行は、ファイルと行を出す。</summary>
    public bool IsBuildError { get; private init; }

    /// <summary>ビルドエラーのファイル（プロジェクトからの相対パス）。ファイルが無ければ空。</summary>
    public string RelativePath => Entry.File;

    /// <summary>ビルドエラーの行（1 から）。行が無ければ 0。</summary>
    public int Line => Entry.Line;

    /// <summary>一覧に出す場所。<c>Scripts\Player.cpp(12)</c> の形。ビルドエラーでファイルが無ければ空。</summary>
    public string LocationText => !IsBuildError || RelativePath.Length == 0 ? ""
        : Line > 0 ? $"{RelativePath}({Line})" : RelativePath;

    /// <summary>ビルドエラーの行を作る。<paramref name="entry"/> の File と Line に、相対パスと行を入れておく。</summary>
    internal static ConsoleEntryViewModel ForBuildError(LogEntry entry) => new(entry) { IsBuildError = true };

    /// <summary>Collapse のときの回数。Collapse していないときは 1。</summary>
    public int Count
    {
        get => _count;
        internal set => SetProperty(ref _count, value);
    }
}
