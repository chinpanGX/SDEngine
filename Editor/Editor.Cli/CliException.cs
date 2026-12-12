namespace SDEngine.Editor.Cli;

/// <summary>操作の失敗（終了コード 1）。メッセージは標準エラーに 1 行で書く。</summary>
public class CliException(string message) : Exception(message);

/// <summary>使い方の誤り（終了コード 2）。使い方と一緒に標準エラーに書く。</summary>
public sealed class CliUsageException(string message) : Exception(message);
