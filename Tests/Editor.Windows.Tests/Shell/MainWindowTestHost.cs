using System.Windows;
using System.Windows.Automation;
using System.Windows.Media;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Settings;
using SDEngine.Editor.Registration;
using SDEngine.Editor.UiTests;
using SDEngine.Editor.Windows.Tests.Theme;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Shell;

/// <summary>
/// テーマを読み込んだアプリケーションで、本物の MainWindow を画面の外に表示する。
/// 設定は一時フォルダに置き、接続は始めない（Runtime.exe は起こさない）。STA のスレッドで使う。
/// </summary>
internal sealed class MainWindowTestHost : IDisposable
{
    private readonly TempFolder _settings;

    private MainWindowTestHost(TempFolder settings, MainWindow window, PanelCatalog panels)
    {
        _settings = settings;
        Window = window;
        Panels = panels;
    }

    public MainWindow Window { get; }

    /// <summary>窓に渡したパネルの一覧。パネルの ViewModel を、窓と同じ道で引くために出す。</summary>
    public PanelCatalog Panels { get; }

    /// <param name="projectRoot">開くプロジェクトの根。null なら既定のプロジェクト。</param>
    /// <param name="connection">ランタイムとの接続。null なら、どこにもつながない接続を作る。</param>
    public static MainWindowTestHost Show(
        double width = 1280, string? projectRoot = null, TestSceneOptions? testScene = null, RuntimeConnectionManager? connection = null)
    {
        ThemeInputPartsTests.EnsureThemedApplication();
        var settings = TempFolder.Create();
        var paths = EditorSettingsPaths.FromArgs(["--settings-dir", settings.Path]);
        connection ??= RuntimeConnectionManager.Create(new RuntimeStartupOptions());
        var panels = PanelCatalog.Scan([typeof(App).Assembly, typeof(EditorRegistry).Assembly]);
        var project = EditorProject.FromArgs(projectRoot is null ? [] : [EditorProject.ProjectArgument, projectRoot], AppContext.BaseDirectory);
        var window = new MainWindow(paths, project, connection, panels, new LogStore(), testScene)
        {
            WindowStartupLocation = WindowStartupLocation.Manual,
            Left = -32000,
            Top = -32000,
            Width = width,
            ShowInTaskbar = false,
            ShowActivated = false,
        };
        window.Show();
        window.UpdateLayout();
        return new MainWindowTestHost(settings, window, panels);
    }

    /// <summary>窓の見た目の木から、AutomationId が合う最初の部品を探す。無ければ失敗にする。</summary>
    public T FindByAutomationId<T>(string automationId)
        where T : DependencyObject
    {
        var found = FindAll<T>(e => AutomationProperties.GetAutomationId(e) == automationId).FirstOrDefault();
        Assert.True(found is not null, $"AutomationId {automationId} が見つからない");
        return found!;
    }

    /// <summary>窓の見た目の木から、条件に合う部品を木の順にすべて集める。</summary>
    public List<T> FindAll<T>(Func<T, bool> match)
        where T : DependencyObject
    {
        var result = new List<T>();
        var stack = new Stack<DependencyObject>();
        stack.Push(Window);
        while (stack.Count > 0)
        {
            var node = stack.Pop();
            if (node is T typed && match(typed))
            {
                result.Add(typed);
            }
            for (var i = VisualTreeHelper.GetChildrenCount(node) - 1; i >= 0; i--)
            {
                stack.Push(VisualTreeHelper.GetChild(node, i));
            }
        }
        return result;
    }

    public void Dispose()
    {
        // 閉じると、窓が接続も閉じる。
        Window.Close();
        _settings.Dispose();
    }
}
