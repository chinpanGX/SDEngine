using System.ComponentModel;
using System.Diagnostics;
using System.Windows;
using System.Windows.Threading;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Settings;
using SDEngine.Editor.Registration;
using SDEngine.Editor.Themes;

namespace SDEngine.Editor;

public partial class App : Application
{
    protected override void OnStartup(StartupEventArgs e)
    {
        EditorSettingsPaths paths;
        EditorProject project;
        RuntimeStartupOptions startup;
        TestSceneOptions testScene;
        try
        {
            paths = EditorSettingsPaths.FromArgs(e.Args);
            project = EditorProject.FromArgs(e.Args, AppContext.BaseDirectory);
            startup = project.AddProjectDirectory(RuntimeStartupOptions.FromArgs(e.Args));
            testScene = TestSceneOptions.FromArgs(e.Args);
            // PIX のキャプチャは、ランタイムを --pix 付きで起動したときだけ使える。
            startup = startup with
            {
                RuntimeArguments = RuntimeLaunchSettings.Load(paths.RuntimeLaunchFile)
                    .ResolveRuntimeArguments(startup.RuntimeArguments, () => PixInstallation.IsInstalled()),
            };
        }
        catch (ArgumentException exception)
        {
            ReportStartupError($"起動の引数が正しくない: {exception.Message}", e.Args);
            Shutdown(2);
            return;
        }

        if (project.StartsHub)
        {
            Shutdown(StartHub(e.Args));
            return;
        }

        base.OnStartup(e);
        // 属性で自己登録されたパネルを集める。ID の重なりなどはプログラムの誤りなので、ログに書いて起動を止める。
        PanelCatalog panels;
        try
        {
            panels = PanelCatalog.Scan([typeof(App).Assembly, typeof(EditorRegistry).Assembly]);
        }
        catch (InvalidOperationException exception)
        {
            Trace.TraceError($"パネルの登録が正しくない: {exception.Message}");
            Shutdown(3);
            return;
        }

        // 色とスタイルは、ウィンドウを作る前にアプリの辞書へ入れる
        ThemeResources.Load(Resources);
        // ランタイムとの接続の管理。待ち受けのイベントは、UI スレッドに戻して受ける。
        var context = SynchronizationContext.Current ?? new DispatcherSynchronizationContext(Dispatcher);
        var connection = RuntimeConnectionManager.Create(startup, context);
        // ログの置き場。ランタイムの LogBatch とエディタ自身の警告が入り、ステータスバーと Console が読む。
        var logs = new LogStore();
        MainWindow window;
        try
        {
            MainWindow = window = new MainWindow(paths, project, connection, panels, logs, testScene);
        }
        catch (Exception exception) when (exception is System.IO.IOException or SceneYamlException or SDEngine.Editor.Core.Scene.SceneMigrationException or InvalidOperationException)
        {
            // --test-scene、--select の指定が正しくない（UI テストの誤り）。ランタイムは、まだ起動していない。
            Trace.TraceError($"テスト用のシーンを読めない: {exception.Message}");
            connection.Dispose();
            Shutdown(4);
            return;
        }
        // --no-activate（テスト用）のときは、前面に出さず、フォーカスも取らない。
        window.ShowActivated = !EditorLaunchOptions.HasNoActivate(e.Args);
        window.Show();
        // ランタイムより先に開く。つながったときの全体の送りが、このシーンを送る。
        if (project.ScenePath is { } scenePath)
        {
            window.OpenScene(scenePath);
        }
        // 窓の ViewModel がつながってから、ランタイムを起動する（Connecting の表示を取りこぼさない）。
        connection.Start();
    }

    // Hub を起動し、エディタの終了コードを返す。
    private static int StartHub(string[] args)
    {
        var hub = System.IO.Path.Combine(AppContext.BaseDirectory, "Hub.exe");
        try
        {
            using var process = Process.Start(new ProcessStartInfo(hub) { UseShellExecute = true, WorkingDirectory = AppContext.BaseDirectory });
            return 0;
        }
        catch (Win32Exception exception)
        {
            ReportStartupError($"Hub を起動できない: {hub}: {exception.Message}", args);
            return 5;
        }
    }

    // 窓が出る前に終わる理由を知らせる。--no-activate（テスト用）のときは、閉じる人がいないので画面に出さない。
    private static void ReportStartupError(string message, string[] args)
    {
        Trace.TraceError(message);
        System.Console.Error.WriteLine(message);
        if (!EditorLaunchOptions.HasNoActivate(args))
        {
            MessageBox.Show(message, "SDEngine Editor", MessageBoxButton.OK, MessageBoxImage.Error);
        }
    }
}
