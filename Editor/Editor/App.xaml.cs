using System.Diagnostics;
using System.Windows;
using SDEngine.Editor.Core.Settings;
using SDEngine.Editor.Themes;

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
        // 色とスタイルは、ウィンドウを作る前にアプリの辞書へ入れる（FR-EDT-06）
        ThemeResources.Load(Resources);
        MainWindow = new MainWindow(paths);
        MainWindow.Show();
    }
}
