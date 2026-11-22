using System.ComponentModel;
using System.Diagnostics;
using System.Windows;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Console;
using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Settings;
using SDEngine.Editor.Core.Shell;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Layout;
using SDEngine.Editor.Registration;
using SDEngine.Editor.Shell;
using SDEngine.Editor.Themes;

namespace SDEngine.Editor;

public partial class MainWindow : Window
{
    private readonly LayoutPersistence _layout;
    private readonly RuntimeConnectionManager _connection;
    private readonly RuntimeEventRouter _events;
    private readonly LogStore _logs;

    /// <summary>全編集操作の Undo / Redo の履歴（FR-EDT-08）。シーンの読み込みや編集の要件が、この履歴にコマンドを積む。</summary>
    public UndoStack UndoStack { get; } = new();

    /// <param name="panels">登録したパネル（FR-EDT-11）。</param>
    /// <param name="connection">ランタイムの起動と接続の管理（FR-EDT-13）。窓が閉じるときに閉じる。始めるのは呼ぶ側。</param>
    /// <param name="logs">ログの置き場（FR-EDT-12）。ランタイムのログと、エディタ自身の警告が入る。</param>
    public MainWindow(EditorSettingsPaths paths, RuntimeConnectionManager connection, PanelCatalog panels, LogStore logs)
    {
        _connection = connection;
        _logs = logs;
        // 本物の再生の口は FR-TIME-01〜03 でつなぐ。
        var viewModel = new MainWindowViewModel(
            connection.Channel, new WindowShellCommands(this, panels, () => DockManager, new UndoCommands(UndoStack, new FocusedTextCommitter())), new UnavailablePlaybackControls(), panels.Panels);
        DataContext = viewModel;

        // 接続状態をステータスバーの中央につなぐ（FR-EDT-13）。
        new ConnectionStatusViewModel(connection).ConnectTo(viewModel.StatusBar);

        // ランタイムからのイベントを種類ごとの受け手に渡す（FR-EDT-03）。ピッキング、ギズモの受け手は、それぞれの要件が足す。
        _events = new RuntimeEventRouter(connection.Channel);
        new StatsHandler(viewModel.StatusBar).Attach(_events);
        // ログ（FR-EDT-12）: ランタイムの LogBatch を LogStore に足し、一番新しい 1 件をステータスバーの左に出す。
        new LogBatchHandler(logs).Attach(_events);
        logs.EntryAdded += entry => viewModel.StatusBar.SetLatestLog(entry.Level.ToString(), FirstLine(entry.Message));
        if (logs.Latest is { } latest)
        {
            viewModel.StatusBar.SetLatestLog(latest.Level.ToString(), FirstLine(latest.Message));
        }

        // Console（FR-CON-01）: LogStore につなぐ。パネルを閉じても、ログは持ち続ける。
        var console = new ConsoleViewModel();
        console.Attach(logs);
        panels.ViewModelProvider = type => type == typeof(ConsoleViewModel) ? console : null;

        InitializeComponent();
        ThemeResources.ApplyTo(DockManager);

        _layout = new LayoutPersistence(paths, WriteWarning, panels);
        _layout.Load(DockManager);
    }

    protected override void OnClosing(CancelEventArgs e)
    {
        base.OnClosing(e);
        if (!e.Cancel)
        {
            // 終了時の配置を、次の起動時に復元する（FR-EDT-04）
            _layout.Save(DockManager);
        }
    }

    protected override void OnClosed(EventArgs e)
    {
        base.OnClosed(e);
        _events.Dispose();
        _connection.Dispose();
    }

    // レイアウトの警告（FR-EDT-04）は、LogStore に入れる（Console が出す。FR-CON-01）。デバッガの出力にも書く。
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
