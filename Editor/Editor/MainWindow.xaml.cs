using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Windows;
using System.Windows.Data;
using System.Windows.Input;
using System.Windows.Threading;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Material;
using SDEngine.Editor.Core.Inspector.RenderPipeline;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Console;
using SDEngine.Editor.Core.Debugger;
using SDEngine.Editor.Core.Lighting;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Placement;
using SDEngine.Editor.Core.Playback;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Shortcuts;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.Scripts;
using SDEngine.Editor.Core.Settings;
using SDEngine.Editor.Core.Shell;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Layout;
using SDEngine.Editor.Scene;
using SDEngine.Editor.Platform;
using SDEngine.Editor.Project;
using SDEngine.Editor.Registration;
using SDEngine.Editor.SceneView;
using SDEngine.Editor.Shell;
using SDEngine.Editor.Themes;

namespace SDEngine.Editor;

public partial class MainWindow : Window
{
    private readonly LayoutPersistence _layout;
    private readonly RuntimeConnectionManager _connection;
    private readonly HangDetector _hangDetector;
    private readonly RuntimeStoppedViewModel _runtimeStopped;
    private readonly RuntimeEventRouter _events;
    private readonly LogStore _logs;
    private readonly InspectorViewModel _inspector;
    private readonly LightingViewModel _lighting;
    private readonly RenderPipelineAssetDocument? _pipelineDocument;
    private readonly RenderPipelineAssetEditSender? _pipelineSender;
    private readonly EnvironmentEditSender _environmentSender;
    private readonly HierarchyViewModel _hierarchy;
    private readonly SelectionPruner _selectionPruner;
    private readonly SelectionSync _selectionSync;
    private readonly CreateMenuViewModel _createMenu;
    private readonly SyncSession _sync;
    private readonly EditCommandBuilder _edits;
    private readonly MaterialSyncBridge _materialSync;
    private readonly GizmoSession _gizmo;
    private readonly IDisposable? _assetSource;
    private readonly AssetWatcher? _assetWatcher;
    private readonly ScriptChangeRecorder? _scriptChanges;
    private readonly ScriptBuildCoordinator? _scriptBuild;
    private readonly DocumentReloader? _documentReloader;
    private readonly SceneFileCommands _sceneFiles;
    private readonly WindowTitleViewModel _title;
    private readonly ShortcutMap _shortcuts;

    /// <summary>全編集操作の Undo / Redo の履歴。シーンの読み込みや編集の要件が、この履歴にコマンドを積む。</summary>
    public UndoStack UndoStack { get; } = new();

    /// <summary>未保存のアセット（Volume Profile など）の一覧。File メニューの Save が、未保存のものをすべて書く。</summary>
    public DirtyAssetTracker DirtyAssets { get; } = new();

    /// <summary>開いているシーンの編集用のデータ。シーンの読み込みと編集の要件が、これを使う。</summary>
    public SceneDocument Scene { get; } = new();

    /// <summary>選択。Hierarchy、Scene View、Inspector で共有する。</summary>
    public SelectionService Selection { get; } = new();

    /// <param name="panels">登録したパネル。</param>
    /// <param name="connection">ランタイムの起動と接続の管理。窓が閉じるときに閉じる。始めるのは呼ぶ側。</param>
    /// <param name="logs">ログの置き場。ランタイムのログと、エディタ自身の警告が入る。</param>
    /// <param name="testScene">UI テスト用の起動の引数（<c>--test-scene</c>、<c>--select</c>）。指定が無ければ何も読まない。</param>
    /// <exception cref="InvalidOperationException">テスト用のシーンに、<c>--select</c> の名前のエンティティが無いとき。</exception>
    /// <exception cref="IOException">テスト用のシーンのファイルが読めないとき。</exception>
    /// <exception cref="SceneYamlException">テスト用のシーンのファイルが、シーンのファイルの形でないとき。</exception>
    public MainWindow(
        EditorSettingsPaths paths, RuntimeConnectionManager connection, PanelCatalog panels, LogStore logs, TestSceneOptions? testScene = null)
    {
        _connection = connection;
        _logs = logs;
        // スクリプトの型は、前のビルドが書いた分を読む。このセッションのビルドで増えた型は、次の起動から出る。
        var schema = SchemaDocument.Load(System.IO.Path.Combine(AppContext.BaseDirectory, "schema.json"), FindRepositoryRoot());
        // Scene View。作成メニューの位置が、そのカメラの記録を使うので、先に作る。
        var sceneView = new SceneViewViewModel(Selection, connection.Channel);
        var gameView = new SDEngine.Editor.Core.GameView.GameViewViewModel(connection.Channel, paths.GameViewFile);
        // 作成メニュー: Hierarchy の右クリックと GameObject メニューが同じ項目を使う。作ったものは Scene View の注視点に置く。
        _createMenu = new CreateMenuViewModel(Scene, Selection, UndoStack, schema, new PlacementService(sceneView.CameraState));
        // 再生の口と Time Scale。
        var playback = new PlaybackViewModel(connection.Channel);
        var undoCommands = new UndoCommands(UndoStack, new FocusedTextCommitter());
        var shellCommands = new WindowShellCommands(this, panels, () => DockManager, undoCommands);
        var viewModel = new MainWindowViewModel(connection.Channel, shellCommands, playback, panels.Panels, _createMenu.Items);
        DataContext = viewModel;

        // 接続状態をステータスバーの中央につなぐ。
        new ConnectionStatusViewModel(connection).ConnectTo(viewModel.StatusBar);
        // ランタイムが止まったとき、ハングしたときの表示は、Scene View のパネルの中に出す。ハングの検知は、ランタイムの心拍を見る。
        // どちらも、自動では何もしない（再起動、強制終了は利用者がボタンで選ぶ）。
        var uiContext = SynchronizationContext.Current ?? new DispatcherSynchronizationContext(Dispatcher);
        _hangDetector = new HangDetector(TimeProvider.System, () => connection.Process, new DebuggerProbe());
        _hangDetector.Attach(connection.Channel);
        _runtimeStopped = new RuntimeStoppedViewModel(connection, _hangDetector, uiContext);
        sceneView.RuntimeStopped = _runtimeStopped;

        // ランタイムからのイベントを種類ごとの受け手に渡す。ピッキング、ギズモの受け手は、それぞれの要件が足す。
        _events = new RuntimeEventRouter(connection.Channel);
        new StatsHandler(viewModel.StatusBar).Attach(_events);
        playback.Attach(_events);
        // 再生中にシステムが変えた値: Inspector の表示だけに使う。停止したら捨てる。
        var playValues = new PlayValueStore();
        playValues.Attach(_events, playback);
        // Scene View: 入れ物の HWND をランタイムに渡し、子ウィンドウが受けたフォーカスと Ctrl+Z を受ける。パネルを閉じても、持ち続ける。
        sceneView.Attach(_events, new WpfEditorFocus(new FocusedTextCommitter()));
        // 選択の共有:消えたエンティティを選択から外し、選択の変更を SetSelection でランタイムへ送る（つながっていないあいだは送らず、つないだとき送り直す）。
        _selectionPruner = new SelectionPruner(Scene, Selection);
        _selectionSync = new SelectionSync(Selection, connection.Channel);
        // ログ:ランタイムの LogBatch を LogStore に足し、一番新しい 1 件をステータスバーの左に出す。
        new LogBatchHandler(logs).Attach(_events);
        logs.EntryAdded += entry => viewModel.StatusBar.SetLatestLog(entry.Level.ToString(), FirstLine(entry.Message));
        if (logs.Latest is { } latest)
        {
            viewModel.StatusBar.SetLatestLog(latest.Level.ToString(), FirstLine(latest.Message));
        }

        // Console:LogStore につなぐ。パネルを閉じても、ログは持ち続ける。
        var console = new ConsoleViewModel();
        console.Attach(logs);
        // Inspector:シーンと選択と Undo の履歴につなぐ。型情報は、ビルドで出力にコピーした schema.json から読む。
        // 読めないときは、起動を止める（出力に schema.json が無いのはビルドの誤り）。型情報は、メニュー（GameObject の作成の項目）より前に読む。
        // Volume の Inspector は、Profile の置き場（開いている Profile。保存の操作で書く未保存の一覧につなぐ）が要る。
        // GUID の表（AssetDatabase）は先に作って走査し、Profile の置き場と Project で同じものを使う。リポジトリが見つからないときは、表の無いまま（パスのまま引く）。
        var repositoryRoot = FindRepositoryRoot();
        var database = repositoryRoot is null ? null : CreateDatabase(repositoryRoot, logs);
        var profiles = new VolumeProfileStore(schema, repositoryRoot ?? VolumeProfileStore.FindProjectRoot(testScene?.ScenePath), DirtyAssets, database);
        // Render Pipeline Asset:--select-asset のファイル、無ければ Assets/Settings/ の先頭の .renderpipeline を、未保存の一覧に載せて読む。
        // 無ければ既定のファイルを作る。複数あれば Console に警告を出す。--select-asset のときだけ Inspector に出す。
        _pipelineDocument = LoadPipelineDocument(testScene, repositoryRoot ?? VolumeProfileStore.FindProjectRoot(testScene?.ScenePath), message => logs.AddEditorEntry(LogLevel.Warning, message));
        if (_pipelineDocument is not null)
        {
            DirtyAssets.Register(_pipelineDocument);
        }
        // アセット参照の欄は、GUID の表と Assets/ のファイルの一覧から、名前と選択リストを作る。表が無いとき（リポジトリが見つからない）は、名前を引かない。
        var assetCatalog = repositoryRoot is not null && database is not null
            ? new AssetReferenceCatalog(database, new PhysicalAssetFileSystem(repositoryRoot))
            : null;
        // Material の Inspector:開いている Material の置き場（未保存の一覧につなぐ）と、アセットの選択（Project の .mat のダブルクリックと --select-asset が入れる）。
        var materials = new MaterialStore(repositoryRoot ?? VolumeProfileStore.FindProjectRoot(testScene?.ScenePath), DirtyAssets);
        var assetSelection = new AssetSelectionService();
        // アセットの GUID（32 桁）から、プロジェクトのパスを引く（Prefab の元のファイルと、落としたアセット）。
        Func<string, string?>? pathOfGuid = database is null
            ? null
            : guid => AssetGuid.TryParse(guid, out var parsed) && database.TryGetPath(parsed, out var path) ? path : null;
        // Prefab の上書きの Apply と Revert（プロジェクトを開いていないときは、Prefab のファイルを引けないので無い）。
        var prefabOverrides = database is null ? null : new PrefabApplyRevert(Scene, UndoStack, database, schema, WriteWarning);
        _inspector = new InspectorViewModel(
            Scene, Selection, UndoStack, schema, new ShellBrowser(), profiles, assetCatalog, materials, assetSelection,
            path => _pipelineDocument is not null && IsSameFile(_pipelineDocument.Path, path, repositoryRoot) ? _pipelineDocument : null,
            (path, index) => OpenVrmMaterial(repositoryRoot, path, index, connection.Channel, assetCatalog),
            playValues, pathOfGuid, prefabOverrides,
            path => OpenInputManager(repositoryRoot, path));
        // モデルのドラッグ配置:ランタイムが知らせたドロップ（DropOnView）を受け、面の位置とノード構成を問い合わせて、階層まるごとを 1 回の Undo で作る。
        // ランタイムが止まっている間は何もせず、「ランタイムを起動してください」を出す。
        RuntimeRequiredGuard? runtimeGuard = null;
        RuntimeQueryService? modelQueries = null;
        PrefabInstantiator? prefabs = null;
        if (database is not null)
        {
            // Prefab のドロップ（Scene View と Hierarchy）で、インスタンスを足す。
            prefabs = new PrefabInstantiator(Scene, Selection, UndoStack, database, schema, WriteWarning);
            runtimeGuard = new RuntimeRequiredGuard(connection);
            runtimeGuard.NoticeRaised += WriteWarning;
            modelQueries = new RuntimeQueryService(connection.Channel);
            new ModelDropPlacer(
                Scene,
                Selection,
                UndoStack,
                schema,
                modelQueries,
                pathOfGuid!,
                database.GetSubAssets,
                runtimeGuard.TryRequire,
                WriteWarning,
                prefabs).Attach(_events);
        }
        // ランタイムとの同期:編集の命令に epoch と seq を付けて送り、Ack と digest でずれを見つけて全体を送り直す。
        // 全体送りは、ランタイムの RuntimeReady のあとに始める（接続の管理に渡す。始めるのは App が connection.Start() を呼んだとき）。
        // 編集の命令（EditCommandBuilder）も、この同期のチャネルへ送る。同期の警告（digest のずれなど）は LogStore に入れる。
        var syncContext = SynchronizationContext.Current ?? new DispatcherSynchronizationContext(Dispatcher);
        _sync = new SyncSession(connection.Channel, Scene, schema, new CompositeSyncDocumentSource(new VolumeProfileSyncSource(profiles), new MaterialSyncSource(materials), new RenderPipelineAssetSyncSource(_pipelineDocument)), context: syncContext);
        _sync.WarningRaised += message => logs.AddEditorEntry(LogLevel.Warning, message);
        _edits = new EditCommandBuilder(Scene, _sync);
        // Material の編集は DocPatch / DocSet でランタイムへ送る。
        _materialSync = new MaterialSyncBridge(materials, _sync);
        // シーンの環境の編集と Undo は DocPatch で送る。
        _environmentSender = new EnvironmentEditSender(Scene, _sync);
        // Render Pipeline Asset の編集と Undo は、DocPatch（参照は DocSet）でランタイムへ送る。
        if (_pipelineDocument is not null)
        {
            _pipelineSender = new RenderPipelineAssetEditSender(_pipelineDocument, _sync);
        }
        // ギズモのドラッグ:ランタイムが先に動かして見せた Transform を、1 回の Undo にする。ドラッグ中は digest の確認を止める。
        _gizmo = new GizmoSession(Scene, UndoStack, _sync, dragging => _sync.IsDragging = dragging);
        _gizmo.Attach(_events);
        _gizmo.AttachConnection(connection);
        connection.AttachSync(_sync);
        // 再生の停止のあとの全体送りと、再生状態ごとの digest の判定。
        playback.AttachSync(_sync);
        // UI テストのシーンと選択。Inspector がつながってから読む（選択の変更を受けて、中身を作る）。
        // パスで保存したシーンの Volume の Profile の参照は、読んだあとに GUID に直す。
        testScene?.Apply(Scene, Selection, schema, database);
        // --select-asset。シーンの選択のあとに入れる（アセットの選択が、エンティティの選択を外す）。
        testScene?.ApplyAssetSelection(assetSelection);
        // シーンの保存と読み込み:File メニューの New Scene、Open Scene、Save、Save As と、終了時の保存確認。
        // Save は、シーンと一緒に未保存のアセット（Profile）もすべて書く。別のシーンに替えたら、ランタイムへ全体を送り直す。
        var serializer = new SceneSerializer(schema, database: database);
        var dialogs = new WpfSceneDialogs(this, repositoryRoot);
        var saveService = new SaveService(Scene, serializer, DirtyAssets, dialogs, database);
        var guard = new UnsavedChangesGuard(Scene, DirtyAssets, dialogs, saveService);
        _sceneFiles = new SceneFileCommands(Scene, serializer, saveService, guard, dialogs, UndoStack, Selection, database);
        shellCommands.AttachSceneFiles(_sceneFiles);
        saveService.Failed += ReportSceneError;
        _sceneFiles.Failed += ReportSceneError;
        _sceneFiles.SceneReplaced += (_, _) => _sync.RequestFullResync(SyncReason.SceneOpen);
        // Prefab Mode: 開いている間は、シーンを退避して、同じドキュメントに Prefab の中身を入れる。開閉のたびに、ランタイムへ全体を送り直す。
        var prefabStage = database is null ? null : new PrefabStage(Scene, UndoStack, Selection, database, schema, WriteWarning);
        if (prefabStage is not null)
        {
            prefabStage.Changed += () => _sync.RequestFullResync(SyncReason.SceneOpen);
        }
        _sceneFiles.PrefabStage = _inspector.PrefabStage = sceneView.PrefabStage = prefabStage;
        _title = new WindowTitleViewModel(Scene, DirtyAssets);
        // Hierarchy:シーンと選択と Undo の履歴につなぐ。テスト用のシーンを読んだあとに作る（最初から全部の行を作る）。パネルを閉じても、持ち続ける。
        _hierarchy = new HierarchyViewModel(Scene, Selection, UndoStack)
        {
            // 元の Prefab がプロジェクトに無いインスタンスを、赤い名前にする。
            PrefabExists = pathOfGuid is null ? null : guid => pathOfGuid(guid) is not null,
            PrefabStage = prefabStage,
        };
        // Project から Hierarchy へのモデルのドロップ: ノード構成をランタイムに問い合わせて、階層まるごとを 1 回の Undo で作る。止まっている間は落とせない表示にする。
        // Prefab のドロップは、ファイルから読むので、止まっていても落とせる。
        if (database is not null && runtimeGuard is not null && modelQueries is not null && pathOfGuid is not null)
        {
            _hierarchy.ModelDrop = new HierarchyDropHandler(
                Scene,
                modelQueries,
                new ModelEntityBuilder(Scene, Selection, UndoStack, schema, database.GetSubAssets, WriteWarning),
                pathOfGuid,
                () => runtimeGuard.IsAvailable,
                runtimeGuard.TryRequire,
                WriteWarning,
                prefabs);
        }
        // Edit メニューの Duplicate、Delete、Rename は、Hierarchy のコマンドにつなぐ。
        shellCommands.AttachHierarchy(_hierarchy.Commands!);
        // Unity 互換のショートカット 11 個:ランタイムの子ウィンドウが受けた Shortcut と、WPF のキー入力（Hierarchy などにフォーカスがあるとき）が、同じ表を通る。
        // 行き先（Undo、Save、Duplicate など）は、メニューと同じコマンド。表は、行き先がそろったここで作る。
        _shortcuts = ShortcutMap.Create(viewModel.Tools, shellCommands, new FocusSelectionCommand(Selection, connection.Channel));
        new ShortcutDispatcher(_shortcuts, WriteWarning).Attach(_events);
        // Project:リポジトリ直下の Assets/ を読む。ランタイムの接続には依存しない。
        // リポジトリが見つからないとき（配置して動かすなど）は、空の Project のまま（引数の無いコンストラクタ）。
        // GUID と .meta:起動時に Assets/ を走査して、.meta の無い対象のファイルに作る。リネームと移動は、.meta も一緒に動かす。
        var project = repositoryRoot is not null && database is not null ? CreateProject(repositoryRoot, database, logs, paths.ProjectFile) : new ProjectViewModel();
        project.AssetSelection = assetSelection;
        project.OpenPrefab = prefabStage is null ? null : path => prefabStage.Open(path);
        project.OpenScene = repositoryRoot is null ? null : path => _sceneFiles.OpenSceneAt(Path.IsPathRooted(path) ? path : Path.Combine(repositoryRoot, path));
        // Create:エディタが直接ディスクに書く（ランタイムが止まっていても作れる）。書いたファイルは、ファイル監視が二重に取り込まない。
        AssetFactory? assetFactory = null;
        if (database is not null)
        {
            assetFactory = new AssetFactory(database, schema);
            project.CreateAsset = new CreateAssetViewModel(assetFactory, project, assetSelection);
            project.PrefabCreator = new PrefabCreator(Scene, UndoStack, database, schema, new MessageBoxPrefabCreateChoice(this), WriteWarning);
        }
        // ファイル監視とホットリロード:Assets/ の外部の変更を、GUID の表（.meta を含む）と Project の一覧に反映し、開いている Profile を読み直して
        // ランタイムへ全体を送り直す。エディタが自分で書いたファイル（.meta、Profile の保存）は無視する。ソースのアセット（テクスチャ、glTF、HLSL）はランタイムが監視する。
        new AssetReloadedHandler().Attach(_events);
        if (repositoryRoot is not null && database is not null && Directory.Exists(Path.Combine(repositoryRoot, database.AssetsFolder)))
        {
            var source = new FileSystemChangeSource(Path.Combine(repositoryRoot, database.AssetsFolder), syncContext);
            _assetSource = source;
            _assetWatcher = new AssetWatcher(database, source);
            profiles.FileWritten += _assetWatcher.Ledger.Record;
            materials.FileWritten += _assetWatcher.Ledger.Record;
            saveService.FileWritten += _assetWatcher.Ledger.Record;
            if (prefabOverrides is not null)
            {
                prefabOverrides.FileWritten += _assetWatcher.Ledger.Record;
            }
            if (prefabStage is not null)
            {
                prefabStage.FileWritten += _assetWatcher.Ledger.Record;
            }

            if (assetFactory is not null)
            {
                assetFactory.FileWritten += _assetWatcher.Ledger.Record;
                project.PrefabCreator!.FileWritten += _assetWatcher.Ledger.Record;
            }
            // ファイルの追加、削除、移動のあと: Project の一覧を読み直し、元の Prefab が消えた（戻った）インスタンスの名前の色を決め直す。
            _assetWatcher.AssetsChanged += (_, _) =>
            {
                project.Refresh();
                _hierarchy.RefreshPrefabStates();
            };
            _documentReloader = new DocumentReloader(
                profiles, _assetWatcher, new MessageBoxReloadPrompt(this), _ => _sync.RequestFullResync(SyncReason.DocumentReload), UndoStack, logs);
            // スクリプト:保存のたびではなく、エディタにフォーカスが戻ったときにまとめてビルドし、結果を Console に出す。
            _scriptChanges = new ScriptChangeRecorder(source);
            var scriptBuilder = new ScriptBuilder(
                new VswhereBuildToolsLocator(), CreateScriptBuildEnvironment(repositoryRoot),
                new ScriptSchemaGenerator(Path.Combine(AppContext.BaseDirectory, "Runtime.exe")));
            _scriptBuild = new ScriptBuildCoordinator(_scriptChanges, repositoryRoot, scriptBuilder.Build);
            _scriptBuild.BuildCompleted += result => console.ApplyBuildResult(result, repositoryRoot);
            playback.BlockPlayWhile(() => _scriptBuild.HasBuildFailed, message => logs.AddEditorEntry(LogLevel.Error, message));
            // ランタイムは起動のときにだけスクリプトの DLL を読むので、ビルドが通ったら起動し直す。一時停止も再生中として待つ。
            var scriptRestart = new ScriptRestartPolicy(
                () => connection.State != ConnectionState.Stopped,
                () => _sync.PlayState != PlaybackViewModel.Stopped,
                () => connection.RestartRunning("Restarting Runtime to load the rebuilt scripts."));
            _scriptBuild.BuildCompleted += scriptRestart.OnBuildCompleted;
            _sync.PlayStateChanged += _ => scriptRestart.OnPlayStateChanged();
            // ビルドは UI のスレッドで終わるまで待つ。結果は UI のスレッドで Console に書くので、別スレッドとの受け渡しを持たない形にしている。
            _scriptBuild.BuildOnStartup();
        }
        // Rendering Debugger:ランタイムが登録したパネルを、つないだあとに取る。パネルを閉じても、持ち続ける。
        var debugger = new RenderingDebuggerViewModel(connection.Channel);
        debugger.Attach(_events);
        // クリック選択:ランタイムの Picked を選択に反映し、GI パネルが開いていれば選んだ画素に書く。つながっていない（ランタイムが止まっている）あいだは何もしない。
        new ScenePickHandler(Selection, () => connection.State == ConnectionState.Connected, debugger).Attach(_events);
        // Lighting:パネルを閉じても持ち続け、窓を閉じるときに購読を外す。
        // Realtime GI の節は、Rendering Debugger の GI パネルの値と購読を共にする（FR-LGT-02）。
        var realtimeGi = new RealtimeGiViewModel(debugger, _pipelineDocument, () => shellCommands.OpenPanel(SDEngine.Editor.Core.Layout.PanelIds.RenderingDebugger).Execute(null));
        // Active Override の節は、Volume パネルを自分の購読（別の選択）で引く（FR-LGT-03）。
        var activeOverride = new ActiveOverrideViewModel(debugger, Selection, schema);
        _lighting = new LightingViewModel(Scene, UndoStack, realtimeGi, activeOverride);
        panels.ViewModelProvider = type =>
            type == typeof(ConsoleViewModel) ? console
            : type == typeof(RenderingDebuggerViewModel) ? debugger
            : type == typeof(LightingViewModel) ? _lighting
            : type == typeof(SceneViewViewModel) ? sceneView
            : type == typeof(SDEngine.Editor.Core.GameView.GameViewViewModel) ? gameView
            : type == typeof(InspectorPanelViewModel) ? new InspectorPanelViewModel(_inspector)
            : type == typeof(HierarchyPanelViewModel) ? new HierarchyPanelViewModel(_hierarchy, _createMenu)
            : type == typeof(ProjectViewModel) ? project
            : null;

        InitializeComponent();
        ThemeResources.ApplyTo(DockManager);
        PlayTint.AttachToDocking(DockManager);

        _layout = new LayoutPersistence(paths, WriteWarning, panels);
        _layout.Load(DockManager);
        if (TestDockHook.IsRequested())
        {
            var hook = TestDockHook.Create(DockManager);
            System.Windows.Controls.DockPanel.SetDock(hook, System.Windows.Controls.Dock.Top);
            RootPanel.Children.Insert(0, hook);
        }
        // Project の一覧からのドロップを、マウスを使わずに起こす入口（UI テスト用）。
        if (TestDropHook.IsRequested() && database is not null)
        {
            var dropHook = TestDropHook.Create(
                this,
                (assetPath, fileId, type) => database.TryGetGuid(assetPath, out var guid) && (type ?? AssetTypeResolver.Resolve(assetPath)) is { } resolved
                    ? new AssetDragData(guid, fileId ?? AssetDragData.MainAssetFileId, resolved)
                    : null,
                Scene);
            System.Windows.Controls.DockPanel.SetDock(dropHook, System.Windows.Controls.Dock.Top);
            RootPanel.Children.Insert(0, dropHook);
        }

        // タイトルの未保存マーク（*）と、File メニューのキー（Unity と同じ）。
        SetBinding(TitleProperty, new Binding(nameof(WindowTitleViewModel.Title)) { Source = _title });
        BindShortcuts(_shortcuts);
        BindFileMenuGestures(viewModel.Menu);
    }

    // 表の 11 個を、窓の InputBindings にする。Q / W / E / R、F、F2、Delete は、文字の入力と区別が付かないので、入力欄にフォーカスがあるあいだは受けない。
    private void BindShortcuts(ShortcutMap map)
    {
        foreach (var (chord, command) in map.Commands)
        {
            if (!Enum.TryParse<Key>(chord.Key, ignoreCase: true, out var key))
            {
                WriteWarning($"キーに直せないショートカットを飛ばした: {chord}");
                continue;
            }
            var modifiers = (chord.Ctrl ? ModifierKeys.Control : ModifierKeys.None)
                | (chord.Shift ? ModifierKeys.Shift : ModifierKeys.None)
                | (chord.Alt ? ModifierKeys.Alt : ModifierKeys.None);
            // 修飾キーの無いキーは、KeyGesture の規則（Ctrl か Alt が要る）に合わないので、Key と Modifiers で作る。
            InputBindings.Add(new KeyBinding { Command = chord.HasCommandModifier ? command : new TextInputGuardCommand(command), Key = key, Modifiers = modifiers });
        }
    }

    // File メニューの項目の InputGestureText（Ctrl+S など）を、実際のキーにする。
    private void BindFileMenuGestures(MainMenuViewModel menu)
    {
        var file = menu.Items.First(item => item.Header == "File");
        foreach (var item in file.Children.Where(item => item.Command is not null && item.InputGestureText.Length > 0
            && !(KeyChord.TryParse(item.InputGestureText, out var chord) && _shortcuts.TryGet(chord, out _))))
        {
            InputBindings.Add(new KeyBinding(item.Command, (KeyGesture)new KeyGestureConverter().ConvertFromInvariantString(item.InputGestureText)!));
        }
    }

    // 保存と読み込みの失敗は、Console（LogStore）と画面の両方に出す。
    private void ReportSceneError(string message)
    {
        _logs.AddEditorEntry(LogLevel.Error, message);
        MessageBox.Show(this, message, "Scene", MessageBoxButton.OK, MessageBoxImage.Error);
    }

    private static AssetDatabase CreateDatabase(string repositoryRoot, LogStore logs)
    {
        var database = new AssetDatabase(repositoryRoot, logs);
        database.Refresh();
        return database;
    }

    private static ProjectViewModel CreateProject(string repositoryRoot, AssetDatabase database, LogStore logs, string settingsFile)
    {
        return new ProjectViewModel(new PhysicalAssetFileSystem(repositoryRoot), ProjectViewModel.DefaultRoot, database, logs, settingsFile);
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

    private readonly Dictionary<string, InputManagerAssetDocument> _inputManagers = new(StringComparer.OrdinalIgnoreCase);

    /// <summary>
    /// 入力の設定の <c>.asset</c> を開く。ファイルごとに 1 つの文書を持ち、未保存の一覧に載せる。別の種類の <c>.asset</c> と、読めないときは null。
    /// Runtime はファイルの変更を監視して読み直すので、送り手は作らない。
    /// </summary>
    private InputManagerAssetDocument? OpenInputManager(string? repositoryRoot, string path)
    {
        var full = Path.IsPathRooted(path) || repositoryRoot is null ? path : Path.Combine(repositoryRoot, path);
        if (_inputManagers.TryGetValue(full, out var opened))
        {
            return opened;
        }
        try
        {
            if (InputManagerAssetSerializer.TryReadFile(full) is not { } document)
            {
                return null;
            }
            _inputManagers.Add(full, document);
            DirtyAssets.Register(document);
            return document;
        }
        catch (Exception exception) when (exception is InputManagerAssetException or IOException or UnauthorizedAccessException)
        {
            Trace.TraceError($"入力の設定を読めない: {full}: {exception.Message}");
            return null;
        }
    }

    private readonly Dictionary<string, VrmMaterialOverrides> _vrmDocuments = new(StringComparer.OrdinalIgnoreCase);

    /// <summary>VRM のマテリアルの Inspector を作る。VRM ごとに上書きの文書と送り手を 1 つだけ持つ。</summary>
    private MToonMaterialInspectorViewModel? OpenVrmMaterial(string? repositoryRoot, string path, int index, IRuntimeChannel channel, AssetReferenceCatalog? assets)
    {
        var full = Path.IsPathRooted(path) || repositoryRoot is null ? path : Path.Combine(repositoryRoot, path);
        if (!_vrmDocuments.TryGetValue(full, out var document))
        {
            document = new VrmMaterialOverrides(full, DirtyAssets);
            _vrmDocuments[full] = document;
            _ = new VrmMaterialSyncBridge(document, channel);
        }
        return new MToonMaterialInspectorViewModel(document, index, UndoStack, assets);
    }

    /// <summary>2 つのパスが同じファイルか。相対パスは、リポジトリの直下から。</summary>
    private static bool IsSameFile(string? documentPath, string path, string? repositoryRoot)
    {
        if (documentPath is null)
        {
            return false;
        }
        var full = Path.IsPathRooted(path) || repositoryRoot is null ? path : Path.Combine(repositoryRoot, path);
        return string.Equals(Path.GetFullPath(documentPath), Path.GetFullPath(full), StringComparison.OrdinalIgnoreCase);
    }

    /// <summary>実行ファイルから上へ向かって、SDEngine.slnx のあるフォルダ（リポジトリの直下）を探す。無ければ null。</summary>
    private static string? FindRepositoryRoot()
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

    protected override void OnClosing(CancelEventArgs e)
    {
        base.OnClosing(e);
        // 終了時の保存確認。未保存のシーンとアセットがあれば、Save、Don't Save、Cancel を聞く。
        if (!e.Cancel && !_sceneFiles.ConfirmExit())
        {
            e.Cancel = true;
        }
        if (!e.Cancel)
        {
            // 終了時の配置を、次の起動時に復元する
            _layout.Save(DockManager);
        }
    }

    /// <summary>タイトルバーを暗い表示にした結果。ハンドルができる前は既定値（すべて 0）。</summary>
    public DarkTitleBarResult TitleBarResult { get; private set; }

    protected override void OnSourceInitialized(EventArgs e)
    {
        base.OnSourceInitialized(e);
        TitleBarResult = DarkTitleBar.Apply(
            this, (System.Windows.Media.Color)FindResource("BorderColor"), (System.Windows.Media.Color)FindResource("TextColor"));
        if (!TitleBarResult.Succeeded)
        {
            // 古い Windows では色の属性が無い。既定の見た目のまま続ける。
            WriteWarning($"タイトルバーを暗い表示にできなかった: 暗い表示 0x{TitleBarResult.DarkModeHr:X8}、"
                + $"見出しの色 0x{TitleBarResult.CaptionColorHr:X8}、文字の色 0x{TitleBarResult.TextColorHr:X8}");
        }
    }

    protected override void OnActivated(EventArgs e)
    {
        base.OnActivated(e);
        _scriptBuild?.OnActivated();
    }

    // 配るエディタの一式で動くときは、一式の中のヘッダとインポートライブラリを使う。
    // 一式でなければ、開発のツリーのものを使う。
    private static ScriptBuildEnvironment CreateScriptBuildEnvironment(string repositoryRoot)
    {
        if (ScriptBuildEnvironment.IsPackage(AppContext.BaseDirectory))
        {
            return ScriptBuildEnvironment.FromPackage(AppContext.BaseDirectory);
        }

#if DEBUG
        const ScriptBuildConfiguration configuration = ScriptBuildConfiguration.Debug;
#else
        const ScriptBuildConfiguration configuration = ScriptBuildConfiguration.Release;
#endif
        var library = Path.Combine(repositoryRoot, "Build", "bin", configuration.ToString(), "SDEngine.lib");
        return new ScriptBuildEnvironment([Path.Combine(repositoryRoot, "Runtime")], library, configuration);
    }

    protected override void OnClosed(EventArgs e)
    {
        base.OnClosed(e);
        _scriptChanges?.Dispose();
        _inspector.Dispose();
        _lighting.Dispose();
        _hierarchy.Dispose();
        _selectionSync.Dispose();
        _selectionPruner.Dispose();
        _pipelineSender?.Dispose();
        _environmentSender.Dispose();
        _documentReloader?.Dispose();
        _assetWatcher?.Dispose();
        _assetSource?.Dispose();
        _events.Dispose();
        _gizmo.Dispose();
        _edits.Dispose();
        _materialSync.Dispose();
        _sync.Dispose();
        _runtimeStopped.Dispose();
        _hangDetector.Dispose();
        _connection.Dispose();
    }

    // レイアウトの警告は、LogStore に入れる（Console が出す）。デバッガの出力にも書く。
    private void WriteWarning(string message)
    {
        Trace.TraceWarning(message);
        _logs.AddEditorEntry(LogLevel.Warning, message);
    }

    // ステータスバーは 1 行なので、複数行のメッセージ（シェーダのエラーなど）は最初の行だけ出す。
    private static string FirstLine(string message)
    {
        var end = message.IndexOfAny(['\r', '\n']);
        return end < 0 ? message : message[..end];
    }
}
