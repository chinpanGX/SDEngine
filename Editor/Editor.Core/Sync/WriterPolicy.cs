using SDEngine.Editor.Core.Playback;

namespace SDEngine.Editor.Core.Sync;

/// <summary>
/// 再生状態ごとの書き込み者の表（21 3.4 節「再生状態ごとの書き込み者」。N-21-04、X-01）を、状態ごとの判定にしたもの。
/// 状態は <see cref="PlaybackViewModel.Stopped"/>、<see cref="PlaybackViewModel.Playing"/>、<see cref="PlaybackViewModel.Paused"/>
/// の文字列（大文字と小文字は区別しない）。知らない状態は、一番慎重な側（digest をしない、システムが動かない）に倒す。
/// </summary>
public static class WriterPolicy
{
    /// <summary>digest の確認をするか。Stopped（編集中）のときだけ（X-13）。再生中のシステムの結果は、エディタのデータと違って当然のため。</summary>
    public static bool IsDigestCheckAllowed(string state) => Is(state, PlaybackViewModel.Stopped);

    /// <summary>
    /// ランタイムが観測した値（システムの結果）を、エディタのデータ（ドキュメント）に書くか。どの状態でも書かない
    /// （ドキュメントとディスク上のファイルを書くのは、どの状態でもエディタだけ）。
    /// </summary>
    public static bool WritesRuntimeObservationToDocument(string state) => false;

    /// <summary>「再生中だけ」のシステムがワールドに書くか。Playing のときだけ（Paused は止まった状態を保つ）。</summary>
    public static bool RuntimeSystemsWriteWorld(string state) => Is(state, PlaybackViewModel.Playing);

    /// <summary>利用者の編集を、エディタのデータに入れてランタイムにも送るか。どの状態でも送る（再生中も。X-01、Q-PLAY-02）。</summary>
    public static bool SendsUserEditsToRuntime(string state) => true;

    private static bool Is(string state, string expected) => string.Equals(state, expected, StringComparison.OrdinalIgnoreCase);
}
