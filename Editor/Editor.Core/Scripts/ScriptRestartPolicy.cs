namespace SDEngine.Editor.Core.Scripts;

/// <summary>
/// スクリプトのビルドが通ったときに、ランタイムを再起動する時を決める。ランタイムは、起動のときにだけスクリプトの DLL を読むため。
/// 編集中は、すぐに再起動する。再生中（一時停止を含む）は、再生を壊さないように、再生が止まるまで待ち、止まったときに 1 回だけ再起動する。
/// ビルドが失敗したときと、ランタイムが止まっているときは、再起動しない（止まっているランタイムは、利用者がボタンで起動し直す）。
/// </summary>
/// <param name="isRuntimeRunning">ランタイムが動いているか（つないでいる途中を含む）。</param>
/// <param name="isPlaying">再生中か（一時停止を含む）。</param>
/// <param name="restart">動いているランタイムを再起動する。</param>
public sealed class ScriptRestartPolicy(Func<bool> isRuntimeRunning, Func<bool> isPlaying, Action restart)
{
    private bool _restartPending;

    /// <summary>ビルドが終わったときに呼ぶ。</summary>
    public void OnBuildCompleted(ScriptBuildResult result)
    {
        if (!result.Succeeded || !isRuntimeRunning())
        {
            return;
        }
        if (isPlaying())
        {
            _restartPending = true;
            return;
        }
        restart();
    }

    /// <summary>再生の状態が変わったときに呼ぶ。</summary>
    public void OnPlayStateChanged()
    {
        if (!_restartPending || isPlaying())
        {
            return;
        }
        // ランタイムが落ちて再生が止まったときも、待ちを消す。次に起動するランタイムは、新しい DLL を読むため。
        _restartPending = false;
        if (isRuntimeRunning())
        {
            restart();
        }
    }
}
