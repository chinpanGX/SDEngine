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
/// リポジトリが見つからないときは、表の無いまま動く（<see cref="Database"/> などが null）。
/// </summary>
internal sealed class AssetServices
{
    /// <param name="repositoryRoot">リポジトリの直下。<see cref="FindRepositoryRoot"/> の結果。見つからなければ null。</param>
    /// <param name="warn">Prefab の上書きの警告の出し先。</param>
    public AssetServices(
        string? repositoryRoot, SchemaDocument schema, TestSceneOptions? testScene, LogStore logs, DirtyAssetTracker dirtyAssets,
        SceneDocument scene, UndoStack undo, IRuntimeChannel channel, Action<string> warn)
    {
        RepositoryRoot = repositoryRoot;
        // Volume の Inspector は、Profile の置き場（開いている Profile。保存の操作で書く未保存の一覧につなぐ）が要る。
        // GUID の表（AssetDatabase）は先に作って走査し、Profile の置き場と Project で同じものを使う。リポジトリが見つからないときは、表の無いまま（パスのまま引く）。
        var database = repositoryRoot is null ? null : CreateDatabase(repositoryRoot, logs);
        Database = database;
        Profiles = new VolumeProfileStore(schema, repositoryRoot ?? VolumeProfileStore.FindProjectRoot(testScene?.ScenePath), dirtyAssets, database);
        // Render Pipeline Asset:--select-asset のファイル、無ければ Assets/Settings/ の先頭の .renderpipeline を、未保存の一覧に載せて読む。
        // 無ければ既定のファイルを作る。複数あれば Console に警告を出す。--select-asset のときだけ Inspector に出す。
        PipelineDocument = LoadPipelineDocument(testScene, repositoryRoot ?? VolumeProfileStore.FindProjectRoot(testScene?.ScenePath), message => logs.AddEditorEntry(LogLevel.Warning, message));
        if (PipelineDocument is not null)
        {
            dirtyAssets.Register(PipelineDocument);
        }
        // アセット参照の欄は、GUID の表と Assets/ のファイルの一覧から、名前と選択リストを作る。表が無いとき（リポジトリが見つからない）は、名前を引かない。
        Catalog = repositoryRoot is not null && database is not null
            ? new AssetReferenceCatalog(database, new PhysicalAssetFileSystem(repositoryRoot))
            : null;
        // Material の Inspector:開いている Material の置き場（未保存の一覧につなぐ）と、アセットの選択（Project の .mat のダブルクリックと --select-asset が入れる）。
        Materials = new MaterialStore(repositoryRoot ?? VolumeProfileStore.FindProjectRoot(testScene?.ScenePath), dirtyAssets);
        Selection = new AssetSelectionService();
        // アセットの GUID（32 桁）から、プロジェクトのパスを引く（Prefab の元のファイルと、落としたアセット）。
        PathOfGuid = database is null
            ? null
            : guid => AssetGuid.TryParse(guid, out var parsed) && database.TryGetPath(parsed, out var path) ? path : null;
        // Prefab の上書きの Apply と Revert（プロジェクトを開いていないときは、Prefab のファイルを引けないので無い）。
        PrefabOverrides = database is null ? null : new PrefabApplyRevert(scene, undo, database, schema, warn);
        Documents = new OpenAssetDocuments(dirtyAssets, channel, PipelineDocument);
    }

    public string? RepositoryRoot { get; }

    /// <summary>GUID の表。リポジトリが見つからないときは null。</summary>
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

    /// <summary>アセットの絶対パス。相対パスは、リポジトリの直下から。</summary>
    public string FullPath(string path)
    {
        return Path.IsPathRooted(path) || RepositoryRoot is null ? path : Path.Combine(RepositoryRoot, path);
    }

    /// <summary>実行ファイルから上へ向かって、SDEngine.slnx のあるフォルダ（リポジトリの直下）を探す。無ければ null。</summary>
    public static string? FindRepositoryRoot()
    {
        for (var directory = new DirectoryInfo(AppContext.BaseDirectory); directory is not null; directory = directory.Parent)
        {
            if (File.Exists(Path.Combine(directory.FullName, "SDEngine.slnx")))
            {
                return directory.FullName;
            }
        }
        return null;
    }

    private static AssetDatabase CreateDatabase(string repositoryRoot, LogStore logs)
    {
        var database = new AssetDatabase(repositoryRoot, logs);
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
        catch (Exception exception) when (exception is RenderPipelineAssetException or IOException)
        {
            Trace.TraceError($"Render Pipeline Asset を読めない: {path}: {exception.Message}");
            return null;
        }
    }
}
