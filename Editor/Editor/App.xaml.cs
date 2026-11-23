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
        RuntimeStartupOptions startup;
        TestSceneOptions testScene;
        try
        {
            paths = EditorSettingsPaths.FromArgs(e.Args);
            startup = RuntimeStartupOptions.FromArgs(e.Args);
            testScene = TestSceneOptions.FromArgs(e.Args);
            // PIX のキャプチャは、ランタイムを --pix 付きで起動したときだけ使える（FR-DBG-08）。
            startup = startup with
            {
                RuntimeArguments = RuntimeLaunchSettings.Load(paths.RuntimeLaunchFile)
                    .ResolveRuntimeArguments(startup.RuntimeArguments, () => PixInstallation.IsInstalled()),
            };
        }
        catch (ArgumentException exception)
        {
            Trace.TraceError($"起動の引数が正しくない: {exception.Message}");
            Shutdown(2);
            return;
        }

        base.OnStartup(e);
        // 属性で自己登録されたパネルを集める（FR-EDT-11）。ID の重なりなどはプログラムの誤りなので、ログに書いて起動を止める。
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

        // 色とスタイルは、ウィンドウを作る前にアプリの辞書へ入れる（FR-EDT-06）
        ThemeResources.Load(Resources);
        // ランタイムとの接続の管理。待ち受けのイベントは、UI スレッドに戻して受ける（Q-EDT-03）。
        var context = SynchronizationContext.Current ?? new DispatcherSynchronizationContext(Dispatcher);
        var connection = RuntimeConnectionManager.Create(startup, context);
        // ログの置き場（FR-EDT-12）。ランタイムの LogBatch とエディタ自身の警告が入り、ステータスバーと Console が読む。
        var logs = new LogStore();
        try
        {
            MainWindow = new MainWindow(paths, connection, panels, logs, testScene);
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
        MainWindow.ShowActivated = !EditorLaunchOptions.HasNoActivate(e.Args);
        MainWindow.Show();
        // 窓の ViewModel がつながってから、ランタイムを起動する（Connecting の表示を取りこぼさない）。
        connection.Start();
    }
}
