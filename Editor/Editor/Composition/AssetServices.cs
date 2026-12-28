using System.Diagnostics;
using System.IO;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Settings;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Composition;

/// <summary>
/// アセットまわりの組み立て。GUID の表、アセットの置き場、開いた文書を作る。
/// プロジェクトが無いときは、表の無いまま動く（<see cref="Database"/> などが null）。
/// </summary>
internal sealed class AssetServices
{
    /// <param name="projectRoot">プロジェクトの根（Assets/ のあるフォルダ）。開くプロジェクトが無ければ null。</param>
    /// <param name="warn">Prefab の上書きの警告の出し先。</param>
    public AssetServices(
        string? projectRoot, SchemaDocument schema, TestSceneOptions? testScene, LogStore logs, DirtyAssetTracker dirtyAssets,
        SceneDocument scene, UndoStack undo, IRuntimeChannel channel, Action<string> warn)
    {
        ProjectRoot = projectRoot;
        // Volume の Inspector は、Profile の置き場（開いている Profile。保存の操作で書く未保存の一覧につなぐ）が要る。
        // GUID の表（AssetDatabase）は先に作って走査し、Profile の置き場と Project で同じものを使う。プロジェクトが無いときは、表の無いまま（パスのまま引く）。
        var database = projectRoot is null ? null : CreateDatabase(projectRoot, logs);
        Database = database;
        Profiles = new VolumeProfileStore(schema, projectRoot ?? VolumeProfileStore.FindProjectRoot(testScene?.ScenePath), dirtyAssets, database);
        // Render Pipeline Asset:--select-asset のファイル、無ければ Assets/Settings/ の先頭の .renderpipeline を、未保存の一覧に載せて読む。
        // 無ければ既定のファイルを作る。複数あれば Console に警告を出す。--select-asset のときだけ Inspector に出す。
        PipelineDocument = LoadPipelineDocument(testScene, projectRoot ?? VolumeProfileStore.FindProjectRoot(testScene?.ScenePath), message => logs.AddEditorEntry(LogLevel.Warning, message));
        if (PipelineDocument is not null)
        {
            dirtyAssets.Register(PipelineDocument);
        }
        // アセット参照の欄は、GUID の表と Assets/ のファイルの一覧から、名前と選択リストを作る。表が無いとき（プロジェクトが無い）は、名前を引かない。
        Catalog = projectRoot is not null && database is not null
            ? new AssetReferenceCatalog(database, new PhysicalAssetFileSystem(projectRoot))
            : null;
        // Material の Inspector:開いている Material の置き場（未保存の一覧につなぐ）と、アセットの選択（Project の .mat のダブルクリックと --select-asset が入れる）。
        Materials = new MaterialStore(projectRoot ?? VolumeProfileStore.FindProjectRoot(testScene?.ScenePath), dirtyAssets);
        Selection = new AssetSelectionService();
        // アセットの GUID（32 桁）から、プロジェクトのパスを引く（Prefab の元のファイルと、落としたアセット）。
        PathOfGuid = database is null
            ? null
            : guid => AssetGuid.TryParse(guid, out var parsed) && database.TryGetPath(parsed, out var path) ? path : null;
        // Prefab の上書きの Apply と Revert（プロジェクトを開いていないときは、Prefab のファイルを引けないので無い）。
        PrefabOverrides = database is null ? null : new PrefabApplyRevert(scene, undo, database, schema, warn);
        Documents = new OpenAssetDocuments(dirtyAssets, channel, PipelineDocument, database);
        LayerNames = new LayerNames(OpenPhysicsManager);
        LayerNames.Refresh();
    }

    public string? ProjectRoot { get; }

    /// <summary>GUID の表。プロジェクトが無いときは null。</summary>
    public AssetDatabase? Database { get; }

    public VolumeProfileStore Profiles { get; }

    /// <summary>Render Pipeline Asset。読めないときは null。</summary>
    public RenderPipelineAssetDocument? PipelineDocument { get; }

    /// <summary>アセット参照の欄の名前と選択リスト。GUID の表が無いときは null。</summary>
    public AssetReferenceCatalog? Catalog { get; }

    public MaterialStore Materials { get; }

    public AssetSelectionService Selection { get; }

    /// <summary>アセットの GUID（32 桁）からプロジェクトのパスを引く。GUID の表が無いときは null。</summary>
    public Func<string, string?>? PathOfGuid { get; }

    /// <summary>Prefab の上書きの Apply と Revert。GUID の表が無いときは null。</summary>
    public PrefabApplyRevert? PrefabOverrides { get; }

    public OpenAssetDocuments Documents { get; }

    /// <summary>レイヤーの一覧。物理の設定のファイルができた、消えたときは、呼ぶ側が <see cref="LayerNames.Refresh"/> を呼ぶ。</summary>
    public LayerNames LayerNames { get; }

    /// <summary>アセットの絶対パス。相対パスは、プロジェクトの根から。</summary>
    public string FullPath(string path)
    {
        return Path.IsPathRooted(path) || ProjectRoot is null ? path : Path.Combine(ProjectRoot, path);
    }

    // 開いている文書は、ファイルが消えても残る。消えたら組み込みの一覧に戻すため、先にファイルを見る。
    private PhysicsManagerAssetDocument? OpenPhysicsManager()
    {
        var path = FullPath(RenderPipelineAssetLocator.SettingsFolder + "/" + PhysicsManagerAssetSerializer.FileName);
        return ProjectRoot is not null && File.Exists(path) ? Documents.OpenPhysicsManager(path) : null;
    }

    private static AssetDatabase CreateDatabase(string projectRoot, LogStore logs)
    {
        var database = new AssetDatabase(projectRoot, logs);
        database.Refresh();
        return database;
    }

    /// <summary>
    /// Render Pipeline Asset を読む。<c>--select-asset</c> のファイルがあればそれ、無ければ <c>Assets/Settings/</c> の先頭のファイル。
    /// どちらも無い、または読めないときは null（読めないことはログに残す）。
    /// </summary>
    private static RenderPipelineAssetDocument? LoadPipelineDocument(TestSceneOptions? testScene, string projectRoot, Action<string> warn)
    {
        var path = testScene?.SelectAsset is { } asset && asset.EndsWith(".renderpipeline", StringComparison.OrdinalIgnoreCase)
            ? (Path.IsPathRooted(asset) ? asset : Path.Combine(projectRoot, asset)) : null;
        try
        {
            // --select-asset のファイルはそのまま読む。無ければ Locator が探し、無ければ既定のファイルを作る。複数あれば Console に警告を出す。
            return path is not null ? RenderPipelineAssetSerializer.ReadFile(path) : RenderPipelineAssetLocator.LoadOrCreate(projectRoot, warn);
        }
        catch (Exception exception) when (exception is RenderPipelineAssetException or IOException or UnauthorizedAccessException)
        {
            // 書き込めないフォルダのプロジェクトでは、既定のファイルを作れない。Render Pipeline Asset なしで開く。
            Trace.TraceError($"Render Pipeline Asset を読めない: {path}: {exception.Message}");
            return null;
        }
    }
}
