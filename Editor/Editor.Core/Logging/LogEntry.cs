namespace SDEngine.Editor.Core.Logging;

/// <summary>ログの種類。<c>LogBatch</c> の <c>level</c> の文字列（<c>Info</c>、<c>Warning</c>、<c>Error</c>）と対応する。</summary>
public enum LogLevel
{
    Info,
    Warning,
    Error,
}

/// <summary>
/// ログの 1 件。<c>LogBatch</c> の 1 件（<c>LogEntryMessage</c>）と同じ項目を持つ（FR-EDT-12）。
/// Console（FR-CON-01 の <c>ConsoleViewModel.Add</c>）が受ける型。
/// </summary>
/// <param name="Level">種類。</param>
/// <param name="Time">書いた時刻。</param>
/// <param name="Category">カテゴリ（<c>General</c>、<c>Shader</c> など）。エディタ自身のログは <c>Editor</c>。</param>
/// <param name="Message">本文。</param>
/// <param name="File">元のファイル。無いときは空。</param>
/// <param name="Line">元の行。無いときは 0。</param>
/// <param name="Asset">アセットのパス（シェーダのエラーなど）。無いときは空。</param>
public sealed record LogEntry(
    LogLevel Level,
    DateTimeOffset Time,
    string Category,
    string Message,
    string File = "",
    int Line = 0,
    string Asset = "")
{
    /// <summary>エディタ自身が出すログのカテゴリ。</summary>
    public const string EditorCategory = "Editor";

    /// <summary><c>LogBatch</c> の <c>level</c> の文字列を読む。知らない文字列は <see cref="LogLevel.Info"/> にする。</summary>
    public static LogLevel ParseLevel(string text)
    {
        return text switch
        {
            "Warning" => LogLevel.Warning,
            "Error" => LogLevel.Error,
            _ => LogLevel.Info,
        };
    }
}
