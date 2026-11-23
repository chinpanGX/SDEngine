namespace SDEngine.Editor.Core.Connection;

/// <summary>
/// 接続のときの全体送り（きっかけ <c>Connect</c>）。<see cref="RuntimeConnectionManager"/> は、これがあれば、
/// <c>RuntimeReady</c> のあとに全体送りを始め、<c>SyncApplied</c> を受けたときに Connected にする（FR-EDT-13 の「決めたこと」の 1、FR-EDT-14）。
/// </summary>
public interface IConnectSync
{
    /// <summary>全体送りを始める。ランタイムの <c>RuntimeReady</c> を受けたときに、管理が呼ぶ。</summary>
    void StartConnectSync();

    /// <summary>接続のときの全体送りが、ランタイムに適用されたとき。</summary>
    event Action? ConnectSyncApplied;

    /// <summary>接続のときの全体送りが、続けて失敗して、「同期できません」になったとき。引数は利用者に見せる説明。</summary>
    event Action<string>? ConnectSyncFailed;
}
