using FlaUI.Core.Definitions;
using Xunit;

namespace SDEngine.Editor.UiTests.SceneView;

// Scene View のパネルと子ウィンドウの表示（L2。UI 自動化）。本物の Editor.exe が、実際の Runtime.exe を GPU と Debug Layer を有効にして
// 起動し、Scene パネルの入れ物にランタイムの子ウィンドウが入る。GPU もデスクトップも要る（無いときは理由付きで SKIP）。
public sealed class SceneViewUiTests
{
    [GpuDesktopFact]
    public void TheRuntimeChildWindowExistsAndItsFrameMatchesThePanelWithinOnePixel()
    {
        using var settings = TempFolder.Create();
        using var app = EditorApp.LaunchWithGpuRuntime(settings.Path);
        var view = SceneViewElements.Open(app);

        view.WaitForStatus("attach=1;detach=0");
        var child = view.WaitForChildWindow();

        Assert.True(NativeWindows.IsWindowAlive(child));
        var childRect = NativeWindows.GetScreenRect(child);
        var hostRect = NativeWindows.GetScreenRect(view.ContainerHandle());
        var panel = view.Panel.BoundingRectangle;
        // 入れ物はパネルの中身から再生中の枠を引いた分に広がる（ツールバーは、足す要件が増やす分だけ上に付く）。入れ物と子ウィンドウが 1 画素以内で重なり、
        // 入れ物の外枠がパネルの外枠の中にある。
        Assert.InRange(Math.Abs(childRect.Left - hostRect.Left), 0, 1);
        Assert.InRange(Math.Abs(childRect.Top - hostRect.Top), 0, 1);
        Assert.InRange(Math.Abs(childRect.Right - hostRect.Right), 0, 1);
        Assert.InRange(Math.Abs(childRect.Bottom - hostRect.Bottom), 0, 1);
        var frame = 3 * NativeWindows.GetDpi(child) / 96.0; // 枠の太さ 3（DIP）を物理画素にする
        Assert.InRange(Math.Abs(childRect.Left - (panel.Left + frame)), 0, 1);
        Assert.InRange(Math.Abs(childRect.Right - (panel.Right - frame)), 0, 1);
        Assert.InRange(Math.Abs(childRect.Bottom - (panel.Bottom - frame)), 0, 1);
        Assert.True(childRect.Width > 100 && childRect.Height > 100, $"子ウィンドウが小さすぎる: {childRect}");

        // ランタイムの絵が Scene View に出ている証拠。背景の色（sRGB で 64, 128, 191）に既定のトーンマップ（PBR Neutral）が掛かった色（36, 119, 186）の画素が、子ウィンドウの右下の隅（左上は Stats 窓、ギズモが重なる）にある。
        // 画面全体も、画像として残す（Build/TestResults/scene-view.png）。
        var corner = FlaUI.Core.Capturing.Capture.Rectangle(new System.Drawing.Rectangle(childRect.Right - 12, childRect.Bottom - 12, 8, 8));
        var pixel = corner.Bitmap.GetPixel(4, 4);
        var directory = Path.Combine(BuildOutput.BuildRoot, "TestResults");
        Directory.CreateDirectory(directory);
        FlaUI.Core.Capturing.Capture.Rectangle(new System.Drawing.Rectangle(panel.Left, panel.Top, panel.Width, panel.Height))
            .ToFile(Path.Combine(directory, "scene-view.png"));
        Assert.InRange(pixel.R, 28, 44);
        Assert.InRange(pixel.G, 111, 127);
        Assert.InRange(pixel.B, 178, 194);
        app.CloseNormally();
    }

    [GpuDesktopFact]
    public void TheChildWindowSizeFollowsTheEditorWindowSize()
    {
        using var settings = TempFolder.Create();
        using var app = EditorApp.LaunchWithGpuRuntime(settings.Path);
        var view = SceneViewElements.Open(app);
        view.WaitForStatus("attach=1;detach=0");
        var child = view.WaitForChildWindow();
        var before = NativeWindows.GetScreenRect(child);

        var window = app.MainWindow;
        window.Patterns.Transform.Pattern.Resize(window.BoundingRectangle.Width - 200, window.BoundingRectangle.Height - 120);

        var deadline = DateTime.UtcNow + TimeSpan.FromSeconds(10);
        NativeWindows.Rect after;
        do
        {
            Thread.Sleep(100);
            after = NativeWindows.GetScreenRect(child);
        }
        while (after.Width == before.Width && after.Height == before.Height && DateTime.UtcNow < deadline);

        Assert.True(after.Width < before.Width || after.Height < before.Height, $"子ウィンドウの大きさが変わらない: {before} → {after}");
        var host = NativeWindows.GetScreenRect(view.ContainerHandle());
        Assert.InRange(Math.Abs(after.Width - host.Width), 0, 1);
        Assert.InRange(Math.Abs(after.Height - host.Height), 0, 1);
        // 大きさを変えたあとも、描き先は 1 つのまま（つなぎ直していない）。
        Assert.Equal("attach=1;detach=0", view.Status());
        app.CloseNormally();
    }

    [GpuDesktopFact]
    public void StatsToggleExistsAndTurnsOn()
    {
        using var settings = TempFolder.Create();
        using var app = EditorApp.LaunchWithGpuRuntime(settings.Path);
        SceneViewElements.Open(app);
        var toggle = app.FindElementAnywhere("SceneViewStatsToggle") ?? throw new InvalidOperationException("Stats のトグルが無い");

        Assert.Equal(ToggleState.Off, toggle.Patterns.Toggle.Pattern.ToggleState.Value);
        // 本物のマウスは使わず、Toggle のパターンで押す。
        toggle.Patterns.Toggle.Pattern.Toggle();
        Assert.Equal(ToggleState.On, toggle.Patterns.Toggle.Pattern.ToggleState.Value);
        app.CloseNormally();
    }
}
