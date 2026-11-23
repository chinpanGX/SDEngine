namespace SDEngine.Editor.Core.Connection;

/// <summary>起動したランタイムのプロセス。テストでは偽物に替える。</summary>
public interface IRuntimeProcess : IDisposable
{
    int Id { get; }

    bool HasExited { get; }

    /// <summary>プロセスが終わったとき。引数は終了コード。どのスレッドから呼ぶかは決まっていない。</summary>
    event Action<int>? Exited;

    /// <summary>終わるのを、最長 <paramref name="timeout"/> 待つ。終わっていたら true。</summary>
    bool WaitForExit(TimeSpan timeout);

    /// <summary>強制終了する。すでに終わっていれば何もしない。</summary>
    void Kill();
}

/// <summary><c>Runtime.exe</c> に渡す起動の引数（N-21-08）。</summary>
/// <param name="Port">エディタが待ち受けているポート。</param>
/// <param name="Session">乱数のトークン。<c>Hello</c> で返してもらう。</param>
/// <param name="EditorPid">エディタのプロセス ID。</param>
/// <param name="ExtraArguments">そのまま足す引数（<c>--null-render</c> など）。</param>
public sealed record RuntimeLaunchRequest(int Port, string Session, int EditorPid, IReadOnlyList<string> ExtraArguments);

public interface IRuntimeProcessLauncher
{
    /// <summary>ランタイムを起動する。起動できなければ例外を投げる。</summary>
    IRuntimeProcess Start(RuntimeLaunchRequest request);
}
