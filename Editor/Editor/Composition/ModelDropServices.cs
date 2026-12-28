using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Placement;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Composition;

/// <summary>
/// モデルと Prefab のドロップの組み立て。GUID の表があるときだけ作る（表が無いと、落としたアセットのパスを引けない）。
/// </summary>
internal sealed class ModelDropServices
{
    private readonly AssetDatabase _database;
    private readonly Func<string, string?> _pathOfGuid;
    private readonly SceneDocument _scene;
    private readonly SelectionService _selection;
    private readonly UndoStack _undo;
    private readonly SchemaDocument _schema;
    private readonly Action<string> _warn;
    private readonly PrefabInstantiator _prefabs;
    private readonly RuntimeRequiredGuard _runtimeGuard;
    private readonly RuntimeQueryService _modelQueries;

    /// <param name="queries">ランタイムへの問い合わせの窓口。エディタで 1 つを共有する。</param>
    /// <param name="warn">警告の出し先。「ランタイムを起動してください」の知らせも、ここへ出す。</param>
    public ModelDropServices(
        AssetDatabase database, Func<string, string?> pathOfGuid, SceneDocument scene, SelectionService selection, UndoStack undo,
        SchemaDocument schema, RuntimeConnectionManager connection, RuntimeQueryService queries, RuntimeEventRouter events,
        Action<string> warn)
    {
        _database = database;
        _pathOfGuid = pathOfGuid;
        _scene = scene;
        _selection = selection;
        _undo = undo;
        _schema = schema;
        _warn = warn;
        // モデルのドラッグ配置:ランタイムが知らせたドロップ（DropOnView）を受け、面の位置とノード構成を問い合わせて、階層まるごとを 1 回の Undo で作る。
        // ランタイムが止まっている間は何もせず、「ランタイムを起動してください」を出す。
        // Prefab のドロップ（Scene View と Hierarchy）で、インスタンスを足す。
        _prefabs = new PrefabInstantiator(scene, selection, undo, database, schema, warn);
        _runtimeGuard = new RuntimeRequiredGuard(connection);
        _runtimeGuard.NoticeRaised += warn;
        _modelQueries = queries;
        new ModelDropPlacer(
            scene,
            selection,
            undo,
            schema,
            _modelQueries,
            pathOfGuid,
            database.GetSubAssets,
            _runtimeGuard.TryRequire,
            warn,
            _prefabs).Attach(events);
    }

    /// <summary>
    /// Project から Hierarchy へのモデルのドロップの受け手を作る。ノード構成をランタイムに問い合わせて、階層まるごとを 1 回の Undo で作る。
    /// 止まっている間は落とせない表示にする。Prefab のドロップは、ファイルから読むので、止まっていても落とせる。
    /// </summary>
    public HierarchyDropHandler CreateHierarchyDrop()
    {
        return new HierarchyDropHandler(
            _scene,
            _modelQueries,
            new ModelEntityBuilder(_scene, _selection, _undo, _schema, _database.GetSubAssets, _warn),
            _pathOfGuid,
            () => _runtimeGuard.IsAvailable,
            _runtimeGuard.TryRequire,
            _warn,
            _prefabs);
    }
}
