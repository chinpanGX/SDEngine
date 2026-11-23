namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// フォルダの変更を、まとめて（短い間に重なったものを 1 回にして）知らせる窓口（FR-PRJ-03）。
/// 実際の OS の監視は <see cref="FileSystemChangeSource"/>。テストでは偽物に替える。
/// </summary>
public interface IFileChangeSource : IDisposable
{
    /// <summary>変更の束が届いたとき。UI スレッドで呼ぶ（受け手はスレッドを切り替えなくてよい）。</summary>
    event Action<IReadOnlyList<FileChange>>? Changed;
}
