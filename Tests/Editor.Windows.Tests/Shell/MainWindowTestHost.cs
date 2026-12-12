using System.Windows;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Settings;
using SDEngine.Editor.Registration;
using SDEngine.Editor.UiTests;
using SDEngine.Editor.Windows.Tests.Theme;

namespace SDEngine.Editor.Windows.Tests.Shell;

/// <summary>
/// テーマを読み込んだアプリケーションで、本物の MainWindow を画面の外に表示する。
/// 設定は一時フォルダに置き、接続は始めない（Runtime.exe は起こさない）。STA のスレッドで使う。
/// </summary>
internal sealed class MainWindowTestHost : IDisposable
{
    private readonly TempFolder _settings;

    private MainWindowTestHost(TempFolder settings, MainWindow window)
    {
        _settings = settings;
        Window = window;
    }

    public MainWindow Window { get; }

    public static MainWindowTestHost Show()
    {
        ThemeInputPartsTests.EnsureThemedApplication();
        var settings = TempFolder.Create();
        var paths = EditorSettingsPaths.FromArgs(["--settings-dir", settings.Path]);
        var connection = RuntimeConnectionManager.Create(new RuntimeStartupOptions());
        var panels = PanelCatalog.Scan([typeof(App).Assembly, typeof(EditorRegistry).Assembly]);
        var window = new MainWindow(paths, connection, panels, new LogStore())
        {
            WindowStartupLocation = WindowStartupLocation.Manual,
            Left = -32000,
            Top = -32000,
            ShowInTaskbar = false,
            ShowActivated = false,
        };
        window.Show();
        return new MainWindowTestHost(settings, window);
    }

    public void Dispose()
    {
        // 閉じると、窓が接続も閉じる。
        Window.Close();
        _settings.Dispose();
    }
}
