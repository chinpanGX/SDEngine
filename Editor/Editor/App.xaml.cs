using System.Diagnostics;
using System.Windows;
using SDEngine.Editor.Core.Settings;

namespace SDEngine.Editor;

public partial class App : Application
{
    protected override void OnStartup(StartupEventArgs e)
    {
        EditorSettingsPaths paths;
        try
        {
            paths = EditorSettingsPaths.FromArgs(e.Args);
        }
        catch (ArgumentException exception)
        {
            Trace.TraceError($"起動の引数が正しくない: {exception.Message}");
            Shutdown(2);
            return;
        }

        base.OnStartup(e);
        MainWindow = new MainWindow(paths);
        // --no-activate（テスト用）のときは、前面に出さず、フォーカスも取らない。
        MainWindow.ShowActivated = !EditorLaunchOptions.HasNoActivate(e.Args);
        MainWindow.Show();
    }
}
