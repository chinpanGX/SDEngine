using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Placement;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Core.Hierarchy;

/// <summary>
/// Project から Hierarchy へのドロップ（FR-PRJ-02）。モデル（glTF、FBX。VRM は読み込み（FR-TOON-01）のあと）だけを受け、
/// <c>QueryNodeTree</c> でノード構成を問い合わせ、GUID を発番して、階層まるごとを 1 回の Undo で作る（<see cref="ModelEntityBuilder"/>）。
/// 親は、落とした先のエンティティか、空いた所なら最上位。位置は Unity と同じく原点で、モデルのルートの値のまま。
/// ランタイムが止まっている間は落とせず（<see cref="CanDrop"/> が偽）、落とされたときは「ランタイムを起動してください」を出す（U-12）。
/// Hierarchy の中の並べ替え（<see cref="HierarchyDrop"/>、FR-HIE-02）とは別。UI スレッドで使う。
/// </summary>
public sealed class HierarchyDropHandler
{
    public static readonly TimeSpan NodeTreeTimeout = TimeSpan.FromSeconds(30);

    private readonly SceneDocument _document;
    private readonly RuntimeQueryService _queries;
    private readonly ModelEntityBuilder _builder;
    private readonly Func<string, string?> _pathOfGuid;
    private readonly Func<bool> _isRuntimeAvailable;
    private readonly Func<bool> _tryRequireRuntime;
    private readonly Action<string> _warn;

    /// <param name="pathOfGuid">アセットの GUID からパス（無ければ null）。</param>
    /// <param name="isRuntimeAvailable">ランタイムの協力が要る操作をいま使えるか（<c>RuntimeRequiredGuard.IsAvailable</c>。表示だけで、何も出さない）。</param>
    /// <param name="tryRequireRuntime">使えるか。使えないときは、「ランタイムを起動してください」を出す（<c>RuntimeRequiredGuard.TryRequire</c>）。</param>
    /// <param name="warn">作れなかった理由など（Console に出す）。</param>
    public HierarchyDropHandler(
        SceneDocument document,
        RuntimeQueryService queries,
        ModelEntityBuilder builder,
        Func<string, string?> pathOfGuid,
        Func<bool> isRuntimeAvailable,
        Func<bool> tryRequireRuntime,
        Action<string> warn)
    {
        ArgumentNullException.ThrowIfNull(document);
        ArgumentNullException.ThrowIfNull(queries);
        ArgumentNullException.ThrowIfNull(builder);
        ArgumentNullException.ThrowIfNull(pathOfGuid);
        ArgumentNullException.ThrowIfNull(isRuntimeAvailable);
        ArgumentNullException.ThrowIfNull(tryRequireRuntime);
        ArgumentNullException.ThrowIfNull(warn);
        _document = document;
        _queries = queries;
        _builder = builder;
        _pathOfGuid = pathOfGuid;
        _isRuntimeAvailable = isRuntimeAvailable;
        _tryRequireRuntime = tryRequireRuntime;
        _warn = warn;
    }

    /// <summary>
    /// 落とせるか（落とせる表示にするか）。モデルのアセット本体だけ（サブアセットとほかの種類は不可）で、親にする先があれば（null は最上位）、
    /// ランタイムが動いているとき。
    /// </summary>
    public bool CanDrop(AssetDragData? data, EntityId? parent)
    {
        return IsModel(data, out _) && (parent is not { } id || _document.Contains(id)) && _isRuntimeAvailable();
    }

    /// <summary>落とす。作ったらルートのエンティティの ID。作らなかったら null（理由は <c>warn</c> か、ガードの表示）。</summary>
    public async Task<EntityId?> DropAsync(AssetDragData? data, EntityId? parent)
    {
        if (!IsModel(data, out var path) || (parent is { } id && !_document.Contains(id)))
        {
            return null;
        }
        if (!_tryRequireRuntime())
        {
            return null;
        }
        var guid = data!.Guid.ToString();
        try
        {
            var tree = await _queries.AskAsync<QueryNodeTree, QueryNodeTreeResult>(
                QueryNodeTree.MessageType, new QueryNodeTree { Guid = guid }, NodeTreeTimeout);
            if (!tree.Found)
            {
                _warn($"モデルを置けない（{path}）: {tree.Error}");
                return null;
            }
            // 問い合わせの間に、親が消されたときは、最上位に作る。
            return _builder.Create(guid, path, tree, parent is { } stillThere && _document.Contains(stillThere) ? parent : null, null);
        }
        catch (Exception exception) when (exception is TimeoutException or InvalidOperationException)
        {
            // 応答が来る前に切断された、期限が過ぎた: 作るのを取りやめる（21 の 6.3）。
            _warn($"モデルを置けなかった（{path}）: {exception.Message}");
            return null;
        }
    }

    /// <summary>種類として受けるか（モデルのアセット本体か）。ランタイムの状態は見ない（止まっているときに、起動を促す文を出すかの判断に使う）。</summary>
    public bool IsAcceptedKind(AssetDragData? data)
    {
        return IsModel(data, out _);
    }

    /// <summary>止まっているときは「ランタイムを起動してください」を出す（<c>tryRequireRuntime</c>）。</summary>
    public void NoticeIfRuntimeStopped()
    {
        _ = _tryRequireRuntime();
    }

    /// <summary>
    /// <see cref="DropAsync"/> を、画面のドロップの受け手から、結果を待たずに呼ぶ。想定外の例外も、握りつぶさずに警告にする
    /// （呼び捨てのタスクの例外は、誰にも見えない）。
    /// </summary>
    public async Task DropSafeAsync(AssetDragData? data, EntityId? parent)
    {
        try
        {
            _ = await DropAsync(data, parent);
        }
        catch (Exception exception)
        {
            _warn($"モデルを置けなかった: {exception.Message}");
        }
    }

    private bool IsModel(AssetDragData? data, out string path)
    {
        path = "";
        if (data is null || data.IsSubAsset || _pathOfGuid(data.Guid.ToString()) is not { } found || !ModelEntityBuilder.IsModelPath(found))
        {
            return false;
        }
        path = found;
        return true;
    }
}
