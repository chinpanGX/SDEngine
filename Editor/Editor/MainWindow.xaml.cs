using System.ComponentModel;
using System.Diagnostics;
using System.Windows;
using SDEngine.Editor.Core.Settings;
using SDEngine.Editor.Layout;

namespace SDEngine.Editor;

public partial class MainWindow : Window
{
    private readonly LayoutPersistence _layout;

    public MainWindow(EditorSettingsPaths paths)
    {
        InitializeComponent();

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

    // Console に出すのは「ログとシェーダエラーの Console 表示」（FR-EDT-12）から。それまではデバッガの出力に書く。
    private static void WriteWarning(string message)
    {
        Trace.TraceWarning(message);
    }
}
