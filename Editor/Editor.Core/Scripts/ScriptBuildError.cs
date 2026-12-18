namespace SDEngine.Editor.Core.Scripts;

/// <summary>スクリプトのビルドエラーの 1 件。</summary>
/// <param name="File">エラーの元のファイル。特定のファイルに結び付かないときは空。</param>
/// <param name="Line">1 から数えた行。行が無いときは 0。</param>
/// <param name="Message">利用者に見せるメッセージ。</param>
public sealed record ScriptBuildError(string File, int Line, string Message);
