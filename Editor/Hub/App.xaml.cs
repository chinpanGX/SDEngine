using System.Diagnostics;
using System.IO;
using System.Windows;
using SDEngine.Editor.Core.Hub;
using SDEngine.Editor.Core.Settings;
using SDEngine.Editor.Themes;

namespace SDEngine.Hub;

public partial class App : Application
{
    protected override void OnStartup(StartupEventArgs e)
    {
        HubOptions options;
        try
        {
            options = HubOptions.FromArgs(e.Args);
        }
        catch (ArgumentException exception)
        {
            ReportStartupError($"起動の引数が正しくない: {exception.Message}", e.Args);
            Shutdown(2);
            return;
        }

        base.OnStartup(e);
        // 色とスタイルは、ウィンドウを作る前にアプリの辞書へ入れる
        ThemeResources.Load(Resources);
        var hub = new HubViewModel(options, Path.Combine(AppContext.BaseDirectory, "schema.json"), new EditorLauncher(), new FolderPicker());
        MainWindow = new HubWindow(hub) { ShowActivated = !options.NoActivate };
        MainWindow.Show();
    }

    // --no-activate（テスト用）のときは、閉じる人がいないので画面に出さない。
    private static void ReportStartupError(string message, string[] args)
    {
        Trace.TraceError(message);
        Console.Error.WriteLine(message);
        if (!EditorLaunchOptions.HasNoActivate(args))
        {
            MessageBox.Show(message, "SDEngine Hub", MessageBoxButton.OK, MessageBoxImage.Error);
        }
    }
}
