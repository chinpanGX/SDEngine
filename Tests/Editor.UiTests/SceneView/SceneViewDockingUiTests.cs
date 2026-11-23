using FlaUI.Core.AutomationElements;
using FlaUI.Core.Definitions;
using Xunit;

namespace SDEngine.Editor.UiTests.SceneView;

// FR-SV-01 の受け入れ条件 4 の (1)（U-13。L2。UI 自動化）: フロート → 再ドック → タブ切替 → 非表示 → 再表示の前後で、ランタイムの子ウィンドウの
// HWND が同じ、IsWindow が真、ViewDetach が 0 回（入れ物の ItemStatus が attach=1;detach=0）。
// 自動化の手段: FlaUI の本物のマウス入力は、利用者の入力を奪うので使わない。Editor.exe を <c>--test-dock-hook</c> で起動し、UI 自動化の ValuePattern で
// 入口（TestDockHook）へ「float Scene」「dock Scene」を書く。入口は、AvalonDock の LayoutContent.Float() / Dock() を呼ぶ。
// 非表示 → 再表示: Scene は文書（LayoutDocument）で、AvalonDock の Hide が使えない。Game のタブへ切り替えると Scene の中身は Collapsed になる
// （非表示）。Scene のタブに戻すと再表示になる（タブの選択は UI 自動化の SelectionItemPattern で、マウスを使わない）。
// フロートの窓の中は、UI 自動化の木に出ない（ItemStatus を読めない）。フロートの間は HWND と IsWindow と親の窓（最上位の窓）で確かめ、
// ItemStatus は、メインの窓に戻してから読む。
public sealed class SceneViewDockingUiTests
{
    private static readonly TimeSpan s_timeout = TimeSpan.FromSeconds(20);

    [GpuDesktopFact]
    public void FloatingRedockingAndTabSwitchingKeepTheSameChildWindowAndNeverDetach()
    {
        using var settings = TempFolder.Create();
        using var app = EditorApp.LaunchWithGpuRuntimeAndDockHook(settings.Path);
        var view = SceneViewElements.Open(app);
        view.WaitForStatus("attach=1;detach=0");
        var child = view.WaitForChildWindow();
        var main = app.MainWindow.Properties.NativeWindowHandle.Value;
        var container = NativeWindows.GetParentWindow(child);
        Assert.Equal(main, NativeWindows.GetRootWindow(child));

        // フロート。
        app.DockCommand("float Scene");
        WaitUntil(() => NativeWindows.GetRootWindow(child) != main, "Scene がフロートの窓に移る");
        var floating = NativeWindows.GetRootWindow(child);
        Assert.NotEqual(IntPtr.Zero, floating);
        Assert.True(NativeWindows.IsWindowAlive(child), "フロートしたあとに、子ウィンドウが壊れた");
        Assert.Equal(child, view.FindChild());
        Assert.Equal(container, NativeWindows.GetParentWindow(child));

        // 再ドック。
        app.DockCommand("dock Scene");
        WaitUntil(() => NativeWindows.GetRootWindow(child) == main, "フロートの窓からメインの窓へ戻る");
        view.WaitForStatus("attach=1;detach=0");
        Assert.True(NativeWindows.IsWindowAlive(child), "再ドックしたあとに、子ウィンドウが壊れた");
        Assert.Equal(child, view.WaitForChildWindow());
        Assert.Equal(container, NativeWindows.GetParentWindow(child));

        // タブ切替（非表示 → 再表示）。
        SelectTab(app, "Game");
        Assert.True(NativeWindows.IsWindowAlive(child), "Game タブへ切り替えたあとに、子ウィンドウが壊れた");
        SelectTab(app, "Scene");
        view.WaitForStatus("attach=1;detach=0");
        Assert.Equal(child, view.WaitForChildWindow());
        for (var i = 0; i < 3; i++)
        {
            SelectTab(app, "Game");
            SelectTab(app, "Scene");
        }
        Assert.Equal(child, view.WaitForChildWindow());
        Assert.True(NativeWindows.IsWindowAlive(child));
        Assert.Equal(container, NativeWindows.GetParentWindow(child));
        Assert.Equal("attach=1;detach=0", view.Status());
        app.CloseNormally();
    }

    private static AutomationElement FindTab(EditorApp app, string title)
    {
        return app.MainWindow.FindAllDescendants(cf => cf.ByControlType(ControlType.TabItem))
            .FirstOrDefault(item => item.FindFirstDescendant(cf => cf.ByName(title)) is not null)
            ?? throw new InvalidOperationException($"{title} のタブが見つからない");
    }

    private static void SelectTab(EditorApp app, string title)
    {
        FindTab(app, title).Patterns.SelectionItem.Pattern.Select();
        Thread.Sleep(300);
    }

    private static void WaitUntil(Func<bool> condition, string what)
    {
        var deadline = DateTime.UtcNow + s_timeout;
        while (DateTime.UtcNow < deadline)
        {
            if (condition())
            {
                return;
            }
            Thread.Sleep(100);
        }
        throw new TimeoutException($"{s_timeout.TotalSeconds} 秒以内に、{what} にならなかった");
    }
}
