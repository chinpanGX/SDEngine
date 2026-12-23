using System.IO;
using System.Windows;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Platform;
using SDEngine.Editor.Project;

namespace SDEngine.Editor.Composition;

/// <summary>
/// Project の組み立て。Project の ViewModel と、アセットの作成と削除をつなぐ。
/// リポジトリが見つからないとき（配置して動かすなど）は、空の Project のまま。
/// </summary>
internal sealed class ProjectServices
{
    /// <param name="window">確認のダイアログの親にする窓。</param>
    /// <param name="settingsFile">Project の表示の設定を書くファイル。</param>
    /// <param name="warn">Prefab の作成の警告の出し先。</param>
    public ProjectServices(
        Window window, AssetServices assets, SceneDocument scene, UndoStack undo, SchemaDocument schema, PrefabStage? prefabStage,
        SceneFileCommands sceneFiles, WindowShellCommands shellCommands, InspectorViewModel inspector, HierarchyViewModel hierarchy,
        LogStore logs, string settingsFile, Action<string> warn)
    {
        var repositoryRoot = assets.RepositoryRoot;
        var database = assets.Database;
        // Project:リポジトリ直下の Assets/ を読む。ランタイムの接続には依存しない。
        // リポジトリが見つからないとき（配置して動かすなど）は、空の Project のまま（引数の無いコンストラクタ）。
        // GUID と .meta:起動時に Assets/ を走査して、.meta の無い対象のファイルに作る。リネームと移動は、.meta も一緒に動かす。
        Project = repositoryRoot is not null && database is not null ? CreateProject(repositoryRoot, database, logs, settingsFile) : new ProjectViewModel();
        Project.AssetSelection = assets.Selection;
        Project.OpenPrefab = prefabStage is null ? null : path => prefabStage.Open(path);
        Project.OpenScene = repositoryRoot is null ? null : path => sceneFiles.OpenSceneAt(Path.IsPathRooted(path) ? path : Path.Combine(repositoryRoot, path));
        // Create:エディタが直接ディスクに書く（ランタイムが止まっていても作れる）。書いたファイルは、ファイル監視が二重に取り込まない。
        if (database is not null)
        {
            AssetFactory = new AssetFactory(database, schema);
            Project.CreateAsset = new CreateAssetViewModel(AssetFactory, Project, assets.Selection);
            shellCommands.AttachCreateAsset(Project.CreateAsset);
            Project.PrefabCreator = new PrefabCreator(scene, undo, database, schema, new MessageBoxPrefabCreateChoice(window), warn);
            // 削除:確認のあとに、.meta と一緒にごみ箱へ送る。消えたアセットの文書は閉じる（次の保存で、ファイルを戻さないため）。
            var deleter = new AssetDeleter(
                database, new ShellRecycleBin(), new MessageBoxAssetDeletePrompt(window), scene, prefabStage, assets.Materials, assets.Profiles, assets.Selection, logs);
            AssetDeletion.Connect(Project, deleter, database, assets.Documents, inspector, hierarchy);
        }
    }

    public ProjectViewModel Project { get; }

    /// <summary>アセットを作る部品。GUID の表が無いときは null。</summary>
    public AssetFactory? AssetFactory { get; }

    private static ProjectViewModel CreateProject(string repositoryRoot, AssetDatabase database, LogStore logs, string settingsFile)
    {
        return new ProjectViewModel(new PhysicalAssetFileSystem(repositoryRoot), ProjectViewModel.DefaultRoot, database, logs, settingsFile);
    }
}
