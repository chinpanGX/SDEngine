using System.ComponentModel;
using System.Diagnostics;
using System.Windows;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Settings;
using SDEngine.Editor.Core.Shell;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Layout;
using SDEngine.Editor.Themes;

namespace SDEngine.Editor;

public partial class MainWindow : Window
{
    private readonly LayoutPersistence _layout;
    private readonly RuntimeListener _listener;
    private readonly RuntimeListenerChannel _channel;
    private readonly RuntimeEventRouter _events;

    public MainWindow(EditorSettingsPaths paths)
    {
        // 接続の待ち受けを始めるのは FR-EDT-13。それまでは、止まったままの窓口を ViewModel に渡す。
        _listener = new RuntimeListener();
        _channel = new RuntimeListenerChannel(_listener);
        // 本物の再生の口は FR-TIME-01〜03 でつなぐ。
        var viewModel = new MainWindowViewModel(_channel, new WindowShellCommands(this), new UnavailablePlaybackControls());
        DataContext = viewModel;

        // ランタイムからのイベントを種類ごとの受け手に渡す（FR-EDT-03）。ログ、ピッキング、ギズモの受け手は、それぞれの要件が足す。
        _events = new RuntimeEventRouter(_channel);
        new StatsHandler(viewModel.StatusBar).Attach(_events);

        InitializeComponent();
        ThemeResources.ApplyTo(DockManager);

        _layout = new LayoutPersistence(paths, WriteWarning);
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
        _channel.Dispose();
        _listener.Dispose();
    }

    // Console に出すのは「ログとシェーダエラーの Console 表示」（FR-EDT-12）から。それまではデバッガの出力に書く。
    private static void WriteWarning(string message)
    {
        Trace.TraceWarning(message);
    }
}
