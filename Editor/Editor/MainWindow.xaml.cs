using System.ComponentModel;
using System.Diagnostics;
using System.Windows;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Settings;
using SDEngine.Editor.Core.Shell;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Layout;
using SDEngine.Editor.Registration;
using SDEngine.Editor.Themes;

namespace SDEngine.Editor;

public partial class MainWindow : Window
{
    private readonly LayoutPersistence _layout;
    private readonly RuntimeConnectionManager _connection;
    private readonly RuntimeEventRouter _events;

    /// <param name="panels">登録したパネル（FR-EDT-11）。</param>
    /// <param name="connection">ランタイムの起動と接続の管理（FR-EDT-13）。窓が閉じるときに閉じる。始めるのは呼ぶ側。</param>
    public MainWindow(EditorSettingsPaths paths, RuntimeConnectionManager connection, PanelCatalog panels)
    {
        _connection = connection;
        // 本物の再生の口は FR-TIME-01〜03 でつなぐ。
        var viewModel = new MainWindowViewModel(
            connection.Channel, new WindowShellCommands(this, panels, () => DockManager), new UnavailablePlaybackControls(), panels.Panels);
        DataContext = viewModel;

        // 接続状態をステータスバーの中央につなぐ（FR-EDT-13）。
        new ConnectionStatusViewModel(connection).ConnectTo(viewModel.StatusBar);

        // ランタイムからのイベントを種類ごとの受け手に渡す（FR-EDT-03）。ログ、ピッキング、ギズモの受け手は、それぞれの要件が足す。
        _events = new RuntimeEventRouter(connection.Channel);
        new StatsHandler(viewModel.StatusBar).Attach(_events);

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

    // Console に出すのは「ログとシェーダエラーの Console 表示」（FR-EDT-12）から。それまではデバッガの出力に書く。
    private static void WriteWarning(string message)
    {
        Trace.TraceWarning(message);
    }
}
