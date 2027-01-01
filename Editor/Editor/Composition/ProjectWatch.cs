using System.Diagnostics;
using System.IO;
using System.Windows;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Console;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Playback;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.Scripts;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Project;

namespace SDEngine.Editor.Composition;

/// <summary>
/// ファイル監視とスクリプトのビルドの組み立て。プロジェクトの Assets/ があるときだけ作る。
/// 作るのは、保存の部品、Prefab Mode、Hierarchy、Project がそろったあと（それらのイベントとメソッドを使う）。
/// 破棄はしない。窓が、同期やイベントの受け手との順番を決めて破棄する。
/// </summary>
internal sealed class ProjectWatch
{
    /// <param name="window">読み直しの確認のダイアログの親にする窓。</param>
    /// <param name="engineSourceRoot">エンジンのソースの根。開発のツリーで動くときだけ入る。</param>
    /// <param name="uiContext">ファイルの変更の知らせを UI のスレッドへ戻すための文脈。</param>
    public ProjectWatch(
        Window window, string projectRoot, string? engineSourceRoot, AssetDatabase database, AssetServices assets, ProjectServices project,
        SaveService saveService, SceneDocument scene, PrefabStage? prefabStage, HierarchyViewModel hierarchy, SyncSession sync, PlaybackViewModel playback,
        RuntimeConnectionManager connection, ConsoleViewModel console, UndoStack undo, LogStore logs, SynchronizationContext uiContext)
    {
        // ファイル監視とホットリロード:Assets/ の外部の変更を、GUID の表（.meta を含む）と Project の一覧に反映し、開いている Profile を読み直して
        // ランタイムへ全体を送り直す。エディタが自分で書いたファイル（.meta、Profile の保存）は無視する。ソースのアセット（テクスチャ、glTF、HLSL）はランタイムが監視する。
        var source = new FileSystemChangeSource(Path.Combine(projectRoot, database.AssetsFolder), uiContext);
        Source = source;
        AssetWatcher = new AssetWatcher(database, source);
        // シーンの移動と名前の変更を、書き出すシーンの一覧に反映する。起動の前に動いたファイルも、このときに直る。
        EditorBuildSettingsPaths.Attach(database, AssetWatcher.Ledger, message => Trace.TraceError(message));
        assets.Profiles.FileWritten += AssetWatcher.Ledger.Record;
        assets.Materials.FileWritten += AssetWatcher.Ledger.Record;
        saveService.FileWritten += AssetWatcher.Ledger.Record;
        assets.Documents.FileWritten += AssetWatcher.Ledger.Record;
        if (assets.PrefabOverrides is not null)
        {
            assets.PrefabOverrides.FileWritten += AssetWatcher.Ledger.Record;
        }
        if (prefabStage is not null)
        {
            prefabStage.FileWritten += AssetWatcher.Ledger.Record;
        }

        if (project.AssetFactory is not null)
        {
            project.AssetFactory.FileWritten += AssetWatcher.Ledger.Record;
            project.Project.PrefabCreator!.FileWritten += AssetWatcher.Ledger.Record;
        }
        // ファイルの追加、削除、移動のあと: Project の一覧を読み直し、元の Prefab が消えた（戻った）インスタンスの名前の色を決め直す。
        // 物理の設定ができた、消えたときのために、レイヤーの一覧も引き直す。
        AssetWatcher.AssetsChanged += (_, _) =>
        {
            project.Project.Refresh();
            hierarchy.RefreshPrefabStates();
            assets.LayerNames.Refresh();
        };
        var reloadPrompt = new MessageBoxReloadPrompt(window);
        DocumentReloader = new DocumentReloader(
            assets.Profiles, AssetWatcher, reloadPrompt, _ => sync.RequestFullResync(SyncReason.DocumentReload), undo, logs);
        EditorBuildSettingsReloader = new EditorBuildSettingsReloader(assets.Documents, database, AssetWatcher, reloadPrompt, undo, logs);
        AnimatorControllerReloader = new AnimatorControllerReloader(assets.Documents, database, AssetWatcher, reloadPrompt, undo, logs);
        AudioMixerReloader = new AudioMixerReloader(assets.Documents, database, AssetWatcher, reloadPrompt, undo, logs);
        // スクリプト:保存のたびではなく、エディタにフォーカスが戻ったときにまとめてビルドし、結果を Console に出す。
        ScriptChanges = new ScriptChangeRecorder(source);
        // エンジンのヘッダの場所はビルドのたびに決める。決まらないことを、窓を出せない誤りではなく、ビルドの失敗として Console に出すため。
        ScriptBuild = new ScriptBuildCoordinator(ScriptChanges, projectRoot, projectDir => new ScriptBuilder(
            new VswhereBuildToolsLocator(), CreateScriptBuildEnvironment(engineSourceRoot),
            new ScriptSchemaGenerator(Path.Combine(AppContext.BaseDirectory, "Runtime.exe"))).Build(projectDir));
        ScriptBuild.BuildCompleted += result => console.ApplyBuildResult(result, projectRoot);
        // Prefab を開いているあいだは、ドキュメントのパスが Prefab のファイルになるので、送らない。
        playback.SendPlaySceneFrom(() => PlayScenePath.Resolve(projectRoot, scene.FilePath, prefabStage?.IsOpen == true));
        playback.BlockPlayWhile(() => ScriptBuild.HasBuildFailed, message => logs.AddEditorEntry(LogLevel.Error, message));
        // ランタイムは起動のときにだけスクリプトの DLL を読むので、ビルドが通ったら起動し直す。一時停止も再生中として待つ。
        var scriptRestart = new ScriptRestartPolicy(
            () => connection.State != ConnectionState.Stopped,
            () => sync.PlayState != PlaybackViewModel.Stopped,
            () => connection.RestartRunning("Restarting Runtime to load the rebuilt scripts."));
        ScriptBuild.BuildCompleted += scriptRestart.OnBuildCompleted;
        sync.PlayStateChanged += _ => scriptRestart.OnPlayStateChanged();
        // ビルドは UI のスレッドで終わるまで待つ。結果は UI のスレッドで Console に書くので、別スレッドとの受け渡しを持たない形にしている。
        // 起動のときのビルドは、結果の受け手と再生の止めをつないだあとに行う（先に行うと、結果が Console に出ない）。
        ScriptBuild.BuildOnStartup();
    }

    /// <summary>Assets/ の変更の知らせの元。</summary>
    public IDisposable Source { get; }

    public AssetWatcher AssetWatcher { get; }

    public DocumentReloader DocumentReloader { get; }

    public EditorBuildSettingsReloader EditorBuildSettingsReloader { get; }

    public AnimatorControllerReloader AnimatorControllerReloader { get; }

    public AudioMixerReloader AudioMixerReloader { get; }

    public ScriptChangeRecorder ScriptChanges { get; }

    public ScriptBuildCoordinator ScriptBuild { get; }

    // 配るエディタの一式で動くときは、一式の中のヘッダとインポートライブラリを使う。
    // 一式でなければ、開発のツリーのものを使う。
    private static ScriptBuildEnvironment CreateScriptBuildEnvironment(string? engineSourceRoot)
    {
        if (ScriptBuildEnvironment.IsPackage(AppContext.BaseDirectory))
        {
            return ScriptBuildEnvironment.FromPackage(AppContext.BaseDirectory);
        }
        if (engineSourceRoot is null)
        {
            throw new InvalidOperationException($"エンジンのヘッダと {ScriptBuildEnvironment.EngineLibraryName} が見つからない: {AppContext.BaseDirectory}");
        }

#if DEBUG
        const ScriptBuildConfiguration configuration = ScriptBuildConfiguration.Debug;
#else
        const ScriptBuildConfiguration configuration = ScriptBuildConfiguration.Release;
#endif
        return ScriptBuildEnvironment.FromRepository(engineSourceRoot, configuration);
    }
}
