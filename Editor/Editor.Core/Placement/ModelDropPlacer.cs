using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Placement;

/// <summary>
/// Project から Scene View へドロップしたモデルを、カーソルの下の面に置く（FR-PLC-02。エディタ主導。21 の 6.2）。
/// ランタイムが知らせた <c>DropOnView</c> を受け、<c>PickAt</c>（depth）で面の位置、<c>QueryNodeTree</c> でノード構成を問い合わせ、
/// 揃ったら GUID を発番して、階層まるごとを 1 回の Undo で作る。ルートの原点を交点に置く（AABB で持ち上げない）。
/// 何も無い所は、ランタイムが返す、注視点までの距離の光線上の点に置く。ランタイムが止まっている間は何もせず、ガードが
/// 「ランタイムを起動してください」を出す（U-12）。ルートが複数あるモデルは、モデル名の空のエンティティの下に並べる。
/// サブアセットの fileID は、モデルの <c>.meta</c> の表から、種類と名前で引く（無ければ、同じ種類の中の同じ番号）。
/// UI スレッドで使う。
/// </summary>
public sealed class ModelDropPlacer
{
    public static readonly TimeSpan PickTimeout = TimeSpan.FromSeconds(1);
    public static readonly TimeSpan NodeTreeTimeout = TimeSpan.FromSeconds(30);

    private readonly RuntimeQueryService _queries;
    private readonly Func<string, string?> _pathOfGuid;
    private readonly Func<bool> _tryRequireRuntime;
    private readonly Action<string> _warn;
    private readonly ModelEntityBuilder _builder;

    /// <param name="pathOfGuid">アセットの GUID からパス（無ければ null）。</param>
    /// <param name="subAssets">パスの <c>.meta</c> のサブアセットの表。</param>
    /// <param name="tryRequireRuntime">ランタイムの協力が要る操作に進めるか（<c>RuntimeRequiredGuard.TryRequire</c>）。</param>
    /// <param name="warn">置けなかった理由など（Console に出す）。</param>
    public ModelDropPlacer(
        SceneDocument document,
        SelectionService selection,
        UndoStack undo,
        SchemaDocument schema,
        RuntimeQueryService queries,
        Func<string, string?> pathOfGuid,
        Func<string, IReadOnlyList<MetaSubAsset>> subAssets,
        Func<bool> tryRequireRuntime,
        Action<string> warn)
    {
        _queries = queries;
        _pathOfGuid = pathOfGuid;
        _builder = new ModelEntityBuilder(document, selection, undo, schema, subAssets, warn);
        _tryRequireRuntime = tryRequireRuntime;
        _warn = warn;
    }

    /// <summary><see cref="DropOnView"/> の受け手として、<paramref name="router"/> に登録する。</summary>
    public void Attach(RuntimeEventRouter router)
    {
        router.Register<DropOnView>(message => _ = PlaceSafeAsync(message));
    }

    // 受け手から呼ぶ。想定外の例外も、握りつぶさずに警告にする（呼び捨てのタスクの例外は、誰にも見えない）。
    private async Task PlaceSafeAsync(DropOnView drop)
    {
        try
        {
            await PlaceAsync(drop);
        }
        catch (Exception exception)
        {
            _warn($"モデルを置けなかった: {exception.Message}");
        }
    }

    /// <summary>ドロップを処理する。置いたらルートのエンティティの ID。置かなかったら null（理由は <c>warn</c> か、ガードの表示）。</summary>
    public async Task<EntityId?> PlaceAsync(DropOnView drop)
    {
        var path = _pathOfGuid(drop.Guid);
        if (path is null || !ModelEntityBuilder.IsModelPath(path))
        {
            // モデルでないもの（テクスチャなど）は、Scene View では受けない。
            return null;
        }
        if (!_tryRequireRuntime())
        {
            return null;
        }
        try
        {
            var pickTask = _queries.AskAsync<PickAt, PickAtResult>(
                PickAt.MessageType, new PickAt { ViewId = drop.ViewId, X = drop.X, Y = drop.Y, Mode = PickMode.Depth }, PickTimeout);
            var treeTask = _queries.AskAsync<QueryNodeTree, QueryNodeTreeResult>(
                QueryNodeTree.MessageType, new QueryNodeTree { Guid = drop.Guid }, NodeTreeTimeout);
            // 片方が失敗しても、もう片方の例外を取りこぼさないように、両方を待つ。
            await Task.WhenAll(pickTask, treeTask).ConfigureAwait(true);
            var pick = pickTask.Result;
            var tree = treeTask.Result;
            if (!tree.Found)
            {
                _warn($"モデルを置けない（{path}）: {tree.Error}");
                return null;
            }
            var position = ViewCameraState.ReadVector3(pick.Position) ?? Vector3.Zero;
            return _builder.Create(drop.Guid, path, tree, null, position);
        }
        catch (Exception exception) when (exception is TimeoutException or InvalidOperationException)
        {
            // 応答が来る前に切断された、期限が過ぎた: 配置は取りやめる（21 の 6.3）。
            _warn($"モデルを置けなかった（{path}）: {exception.Message}");
            return null;
        }
    }
}
