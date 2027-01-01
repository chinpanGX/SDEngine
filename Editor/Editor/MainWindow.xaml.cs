using SDEngine.Editor.Core.Inspector.Audio;
using SDEngine.Editor.Core.Sync;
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
using SDEngine.Editor.Core.Inspector.ProjectSettings;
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
using SDEngine.Editor.Core.Settings;
using SDEngine.Editor.Core.Shell;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Composition;
using SDEngine.Editor.Layout;
using SDEngine.Editor.Scene;
using SDEngine.Editor.Platform;
using SDEngine.Editor.Registration;
using SDEngine.Editor.Shell;
using SDEngine.Editor.Themes;

namespace SDEngine.Editor;

public partial class MainWindow : Window
{
    private readonly LayoutPersistence _layout;
    private readonly RuntimeConnectionManager _connection;
    private readonly RuntimeServices _runtime;
    private readonly SyncServices _sync;
    private readonly ProjectWatch? _watch;
    private readonly LogStore _logs;
    private readonly InspectorViewModel _inspector;
    private readonly LightingViewModel _lighting;
    private readonly SDEngine.Editor.Core.AudioMixer.AudioMixerViewModel _audioMixer;
    private readonly AnimatorServices _animator;
    private readonly HierarchyViewModel _hierarchy;
    private readonly PlayHierarchyView _playHierarchy;
    private readonly CreateMenuViewModel _createMenu;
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

    /// <param name="editorProject">開くプロジェクト。</param>
    /// <param name="panels">登録したパネル。</param>
    /// <param name="connection">ランタイムの起動と接続の管理。窓が閉じるときに閉じる。始めるのは呼ぶ側。</param>
    /// <param name="logs">ログの置き場。ランタイムのログと、エディタ自身の警告が入る。</param>
    /// <param name="testScene">UI テスト用の起動の引数（<c>--test-scene</c>、<c>--select</c>）。指定が無ければ何も読まない。</param>
    /// <exception cref="InvalidOperationException">テスト用のシーンに、<c>--select</c> の名前のエンティティが無いとき。</exception>
    /// <exception cref="IOException">テスト用のシーンのファイルが読めないとき。</exception>
    /// <exception cref="SceneYamlException">テスト用のシーンのファイルが、シーンのファイルの形でないとき。</exception>
    public MainWindow(
        EditorSettingsPaths paths, EditorProject editorProject, RuntimeConnectionManager connection, PanelCatalog panels, LogStore logs,
        TestSceneOptions? testScene = null)
    {
        _connection = connection;
        _logs = logs;
        var projectRoot = editorProject.Root;
        // スクリプトの型は、前のビルドが書いた分を読む。このセッションのビルドで増えた型は、次の起動から出る。
        var schema = SchemaDocument.Load(System.IO.Path.Combine(AppContext.BaseDirectory, "schema.json"), projectRoot);
        // Scene View。作成メニューの位置が、そのカメラの記録を使うので、先に作る。
        var sceneView = new SceneViewViewModel(Selection, connection.Channel);
        var gameView = new SDEngine.Editor.Core.GameView.GameViewViewModel(connection.Channel, paths.GameViewFile);
        // 作成メニュー: Hierarchy の右クリックと GameObject メニューが同じ項目を使う。作ったものは Scene View の注視点に置く。
        _createMenu = new CreateMenuViewModel(Scene, Selection, UndoStack, schema, new PlacementService(sceneView.CameraState));
        // 再生の口と Time Scale。
        var playback = new PlaybackViewModel(connection.Channel);
        sceneView.Playback = gameView.Playback = playback;
        var inputCommitter = new FocusedTextCommitter();
        var undoCommands = new UndoCommands(UndoStack, new FocusedTextCommitter(beforeUndo: true));
        var shellCommands = new WindowShellCommands(this, panels, () => DockManager, undoCommands);
        var viewModel = new MainWindowViewModel(connection.Channel, shellCommands, playback, panels.Panels, _createMenu.Items);
        DataContext = viewModel;

        // UI のスレッドへ戻すための文脈。ランタイムの接続、同期、ファイル監視で同じものを使う。
        var uiContext = SynchronizationContext.Current ?? new DispatcherSynchronizationContext(Dispatcher);
        _runtime = new RuntimeServices(connection, Scene, Selection, logs, sceneView, playback, viewModel.StatusBar, uiContext, schema);

        // Console:LogStore につなぐ。パネルを閉じても、ログは持ち続ける。
        var console = new ConsoleViewModel();
        console.Attach(logs);
        var assets = new AssetServices(projectRoot, schema, testScene, logs, DirtyAssets, Scene, UndoStack, connection.Channel, WriteWarning);
        // Inspector:シーンと選択と Undo の履歴につなぐ。型情報は、ビルドで出力にコピーした schema.json から読む。
        // 読めないときは、起動を止める（出力に schema.json が無いのはビルドの誤り）。型情報は、メニュー（GameObject の作成の項目）より前に読む。
        // ランタイムへの問い合わせの窓口は、窓に 1 つだけ作って共有する。応答は corr だけで結び付くので、
        // 2 つ作ると、互いの応答を受け取る。
        var queries = new RuntimeQueryService(connection.Channel);
        _inspector = new InspectorViewModel(
            Scene, Selection, UndoStack, schema, new ShellBrowser(), assets.Profiles, assets.Catalog, assets.Materials, assets.Selection,
            path => assets.Documents.OpenPipeline(assets.FullPath(path)),
            (path, index) => new MToonMaterialInspectorViewModel(assets.Documents.OpenVrm(assets.FullPath(path)), index, UndoStack, assets.Catalog),
            _runtime.PlayValues, assets.PathOfGuid, assets.PrefabOverrides,
            path => assets.Documents.OpenInputManager(assets.FullPath(path)), () => gameView.UiScreenSize,
            path => assets.Documents.OpenPhysicsManager(assets.FullPath(path)),
            path => assets.Documents.OpenPhysicsMaterial(assets.FullPath(path)), assets.LayerNames,
            path => assets.Documents.OpenEditorBuildSettings(assets.FullPath(path)),
            path => assets.Database is { } audioDatabase && audioDatabase.TryGetGuid(path, out var audioGuid)
                ? new AudioClipInspectorViewModel(path, audioGuid.ToString(), connection.Channel, queries)
                : null, _runtime.UiDrivenRects,
            path => projectRoot is not null && assets.Documents.OpenProjectSettings(assets.FullPath(path)) is { } projectSettings
                ? new ProjectSettingsInspectorViewModel(projectSettings, UndoStack, projectRoot)
                : null, _runtime.PlayEntity);
        // モデルと Prefab のドロップは、Inspector のあとにつなぐ。問い合わせの答えを待つ側は、あとから UI スレッドに
        // 戻って続くので、問い合わせの窓口を Inspector より先に作っても、動きは変わらない。
        var modelDrop = assets.Database is { } database && assets.PathOfGuid is { } pathOfGuid
            ? new ModelDropServices(database, pathOfGuid, Scene, Selection, UndoStack, schema, connection, queries, _runtime.Events, WriteWarning)
            : null;
        _sync = new SyncServices(connection, Scene, schema, UndoStack, assets, _runtime.Events, playback, logs, uiContext);
        // UI テストのシーンと選択。Inspector がつながってから読む（選択の変更を受けて、中身を作る）。
        // パスで保存したシーンの Volume の Profile の参照は、読んだあとに GUID に直す。
        testScene?.Apply(Scene, Selection, schema, assets.Database);
        // --select-asset。シーンの選択のあとに入れる（アセットの選択が、エンティティの選択を外す）。
        testScene?.ApplyAssetSelection(assets.Selection);
        // シーンの保存と読み込み:File メニューの New Scene、Open Scene、Save、Save As と、終了時の保存確認。
        // Save は、シーンと一緒に未保存のアセット（Profile）もすべて書く。別のシーンに替えたら、ランタイムへ全体を送り直す。
        var serializer = new SceneSerializer(schema, database: assets.Database);
        var dialogs = new WpfSceneDialogs(this, projectRoot);
        var saveService = new SaveService(Scene, serializer, DirtyAssets, dialogs, assets.Database);
        var guard = new UnsavedChangesGuard(Scene, DirtyAssets, dialogs, saveService);
        _sceneFiles = new SceneFileCommands(
            Scene, serializer, saveService, guard, dialogs, UndoStack, Selection, assets.Database, inputCommitter);
        shellCommands.AttachSceneFiles(_sceneFiles);
        saveService.Failed += ReportSceneError;
        _sceneFiles.Failed += ReportSceneError;
        _sceneFiles.SceneReplaced += (_, _) => _sync.Session.RequestFullResync(SyncReason.SceneOpen);
        var prefabStage = CreatePrefabStage(assets, schema);
        _sceneFiles.PrefabStage = _createMenu.PrefabStage = _inspector.PrefabStage = sceneView.PrefabStage = prefabStage;
        _title = new WindowTitleViewModel(Scene, DirtyAssets);
        // Hierarchy:シーンと選択と Undo の履歴につなぐ。テスト用のシーンを読んだあとに作る（最初から全部の行を作る）。パネルを閉じても、持ち続ける。
        _hierarchy = new HierarchyViewModel(Scene, Selection, UndoStack)
        {
            // 元の Prefab がプロジェクトに無いインスタンスを、赤い名前にする。
            PrefabExists = assets.PathOfGuid is { } prefabPath ? guid => prefabPath(guid) is not null : null,
            PrefabStage = prefabStage,
        };
        // Project から Hierarchy へのモデルのドロップ。GUID の表が無いときは、受け手が無い。
        _hierarchy.ModelDrop = modelDrop?.CreateHierarchyDrop();
        // Edit メニューの Duplicate、Delete、Rename は、Hierarchy のコマンドにつなぐ。
        shellCommands.AttachHierarchy(_hierarchy.Commands!);
        // 再生中は実行中の木を出す。Rename は、画面に出ている行で入力を始めるので、メニューの行き先も替える。
        _playHierarchy = new PlayHierarchyView(_hierarchy, _runtime.PlayHierarchy, Scene, Selection, UndoStack);
        _playHierarchy.PropertyChanged += (_, _) => shellCommands.AttachHierarchy(_playHierarchy.Current.Commands!);
        // パネルを開くたびに購読が増えないよう、1 つだけ作って渡す。
        var hierarchyPanel = new HierarchyPanelViewModel(_playHierarchy, _createMenu);
        shellCommands.AttachPlayerPrefs(new ClearPlayerPrefsCommand(
            connection, projectRoot, PersistentDataPath.FindLocalLow(), new MessageBoxClearPlayerPrefsPrompt(this), logs).Command);
        // Unity 互換のショートカット 11 個:ランタイムの子ウィンドウが受けた Shortcut と、WPF のキー入力（Hierarchy などにフォーカスがあるとき）が、同じ表を通る。
        // 行き先（Undo、Save、Duplicate など）は、メニューと同じコマンド。表は、行き先がそろったここで作る。
        _shortcuts = ShortcutMap.Create(viewModel.Tools, shellCommands, new FocusSelectionCommand(Selection, connection.Channel));
        new ShortcutDispatcher(_shortcuts, WriteWarning).Attach(_runtime.Events);
        var project = new ProjectServices(
            this, assets, Scene, UndoStack, schema, prefabStage, _sceneFiles, shellCommands, _inspector, _hierarchy, logs, paths.ProjectFile, WriteWarning);
        // アセットの読み直しの知らせは、プロジェクトが無くても受ける。
        new AssetReloadedHandler().Attach(_runtime.Events);
        if (projectRoot is not null && assets.Database is { } watched
            && Directory.Exists(Path.Combine(projectRoot, watched.AssetsFolder)))
        {
            _watch = new ProjectWatch(
                this, projectRoot, editorProject.EngineSourceRoot, watched, assets, project, saveService, Scene, prefabStage, _hierarchy, _sync.Session, playback,
                connection, console, UndoStack, logs, uiContext);
        }
        // Rendering Debugger:ランタイムが登録したパネルを、つないだあとに取る。パネルを閉じても、持ち続ける。
        var debugger = new RenderingDebuggerViewModel(connection.Channel);
        debugger.Attach(_runtime.Events);
        // クリック選択:ランタイムの Picked を選択に反映し、GI パネルが開いていれば選んだ画素に書く。つながっていない（ランタイムが止まっている）あいだは何もしない。
        new ScenePickHandler(Selection, () => connection.State == ConnectionState.Connected, debugger).Attach(_runtime.Events);
        // Lighting:パネルを閉じても持ち続け、窓を閉じるときに購読を外す。
        // Realtime GI の節は、Rendering Debugger の GI パネルの値と購読を共にする（FR-LGT-02）。
        var realtimeGi = new RealtimeGiViewModel(debugger, assets.PipelineDocument, () => shellCommands.OpenPanel(SDEngine.Editor.Core.Layout.PanelIds.RenderingDebugger).Execute(null));
        // Active Override の節は、Volume パネルを自分の購読（別の選択）で引く（FR-LGT-03）。
        var activeOverride = new ActiveOverrideViewModel(debugger, Selection, schema);
        _lighting = new LightingViewModel(Scene, UndoStack, realtimeGi, activeOverride);
        // Animator:1 つだけ作る。閉じたパネルを開き直しても、同じ Controller を出すため。
        _animator = new AnimatorServices(
            assets, Scene, Selection, UndoStack, connection.Channel, playback, _runtime.Events, _runtime.PlayEntity, _inspector.ShowAnimatorSelection);
        // Audio Mixer:パネルを閉じても持ち続け、窓を閉じるときに購読を外す。
        _audioMixer = AudioMixerServices.Create(this, assets, Scene, UndoStack, prefabStage, connection.Channel, logs);
        panels.ViewModelProvider = type =>
            type == typeof(ConsoleViewModel) ? console
            : type == typeof(RenderingDebuggerViewModel) ? debugger
            : type == typeof(LightingViewModel) ? _lighting
            : type == typeof(SDEngine.Editor.Core.AudioMixer.AudioMixerViewModel) ? _audioMixer
            : type == typeof(SDEngine.Editor.Core.Animator.AnimatorWindowViewModel) ? _animator.Window
            : type == typeof(SceneViewViewModel) ? sceneView
            : type == typeof(SDEngine.Editor.Core.GameView.GameViewViewModel) ? gameView
            : type == typeof(InspectorPanelViewModel) ? new InspectorPanelViewModel(_inspector)
            : type == typeof(HierarchyPanelViewModel) ? hierarchyPanel
            : type == typeof(ProjectViewModel) ? project.Project
            : null;

        InitializeComponent();
        ThemeResources.ApplyTo(DockManager);
        PlayTint.AttachToDocking(DockManager);

        _layout = new LayoutPersistence(paths, WriteWarning, panels);
        _layout.Load(DockManager);
        InsertTestHooks(assets.Database);

        // タイトルの未保存マーク（*）と、File メニューのキー（Unity と同じ）。
        SetBinding(TitleProperty, new Binding(nameof(WindowTitleViewModel.Title)) { Source = _title });
        BindShortcuts(_shortcuts);
        BindFileMenuGestures(viewModel.Menu);
    }

    // Prefab Mode: 開いている間は、シーンを退避して、同じドキュメントに Prefab の中身を入れる。開閉のたびに、ランタイムへ全体を送り直す。
    private PrefabStage? CreatePrefabStage(AssetServices assets, SchemaDocument schema)
    {
        var prefabStage = assets.Database is null ? null : new PrefabStage(Scene, UndoStack, Selection, assets.Database, schema, WriteWarning);
        if (prefabStage is not null)
        {
            prefabStage.Changed += () => _sync.Session.RequestFullResync(SyncReason.SceneOpen);
        }
        return prefabStage;
    }

    /// <summary>シーンを開く。開けないときは、Console と画面に理由を出し、今のシーンのまま続ける。</summary>
    public void OpenScene(string path)
    {
        _sceneFiles.OpenPath(path);
    }

    // UI テスト用の入口を、窓の上の端に足す。起動の引数で頼まれたときだけ足す。
    private void InsertTestHooks(AssetDatabase? database)
    {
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
    }

    // 表の 11 個を、窓の InputBindings にする。Q / W / E / R、F、F2、Delete は、文字の入力と区別が付かないので、入力欄から来たキーは受けない。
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
            // KeyBinding は、入力欄から来たキーも処理済みにする。そのため、修飾キーの無いキーは、入力欄を外す PlainKeyGesture で受ける。
            InputBindings.Add(chord.HasCommandModifier
                ? new KeyBinding { Command = command, Key = key, Modifiers = modifiers }
                : new InputBinding(command, new PlainKeyGesture(key)));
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
        _watch?.ScriptBuild.OnActivated();
    }

    protected override void OnClosed(EventArgs e)
    {
        base.OnClosed(e);
        _watch?.ScriptChanges.Dispose();
        _inspector.Dispose();
        _lighting.Dispose();
        _audioMixer.Dispose();
        _playHierarchy.Dispose();
        _hierarchy.Dispose();
        _runtime.SelectionSync.Dispose();
        _runtime.SelectionPruner.Dispose();
        _sync.PipelineSender?.Dispose();
        _sync.EnvironmentSender.Dispose();
        _watch?.DocumentReloader.Dispose();
        _watch?.EditorBuildSettingsReloader.Dispose();
        _watch?.AnimatorControllerReloader.Dispose();
        _animator.Dispose();
        _watch?.AudioMixerReloader.Dispose();
        _watch?.AssetWatcher.Dispose();
        _watch?.Source.Dispose();
        _runtime.Events.Dispose();
        _sync.Gizmo.Dispose();
        _sync.Edits.Dispose();
        _sync.Materials.Dispose();
        _sync.Session.Dispose();
        _runtime.Stopped.Dispose();
        _runtime.HangDetector.Dispose();
        _connection.Dispose();
    }

    // レイアウトの警告は、LogStore に入れる（Console が出す）。デバッガの出力にも書く。
    private void WriteWarning(string message)
    {
        Trace.TraceWarning(message);
        _logs.AddEditorEntry(LogLevel.Warning, message);
    }
}
