using FlaUI.Core.AutomationElements;
using FlaUI.Core.Definitions;
using Xunit;

namespace SDEngine.Editor.UiTests.SceneView;

// Gizmos メニューの表示切替の動作検証の証拠（L2。UI 自動化）。本物の Editor.exe の Gizmos メニューを、UI Automation の
// ExpandCollapse と Toggle のパターンで操作し（本物のマウスとキーボードは使わない）、Grid と Icons を切り替えるたびに
// Scene View のスクリーンショットを Build/TestResults/gizmos-menu/ に残す。
// 切り替えで画面が変わること（Grid が消える、Icons が消える）は、画像のバイト列の違いで確かめる。
// GPU もデスクトップも要る（無いときは理由付きで SKIP）。
public sealed class GizmosMenuScreenshotUiTests
{
    private const string Scene = "Tests/Scenes/picking_basic.scene";

    private static readonly TimeSpan s_settle = TimeSpan.FromMilliseconds(1500);

    [GpuDesktopFact]
    public void TogglingGridAndIconsChangesTheSceneViewImage()
    {
        using var app = EditorApp.LaunchWithGpuRuntimeAndScene(Scene, select: "Cube A");
        var view = SceneViewElements.Open(app);
        view.WaitForStatus("attach=1;detach=0");
        var child = view.WaitForChildWindow();

        // グリッドは水平の面なので、カメラが面と同じ高さにあると見えない。右ボタンを押したまま、E キー（上へ）を少し押して上がり、
        // 下向きに傾けて、グリッドを画面に出す（PostMessage。実際のカーソルとキーボードは使わない）。
        var rect = NativeWindows.GetScreenRect(child);
        var (cx, cy) = (rect.Width / 2, rect.Height / 2);
        NativeWindows.PostMouse(child, 0x0204, cx, cy, 0x0002);
        NativeWindows.PostKeyDown(child, 'E');
        Thread.Sleep(600);
        NativeWindows.PostKeyUp(child, 'E');
        for (var step = 1; step <= 6; step++)
        {
            NativeWindows.PostMouse(child, 0x0200, cx, cy + (20 * step), 0x0002);
        }
        NativeWindows.PostMouse(child, 0x0205, cx, cy + 120);

        var directory = Path.Combine(BuildOutput.RepositoryRoot, "Build", "TestResults", "gizmos-menu");
        Directory.CreateDirectory(directory);

        var allOn = Shot(view, directory, "1_grid-on_icons-on.png");

        Toggle(app, "SceneViewGizmos_Grid", expectedChecked: false);
        var gridOff = Shot(view, directory, "2_grid-off_icons-on.png");

        Toggle(app, "SceneViewGizmos_Grid", expectedChecked: true);
        Toggle(app, "SceneViewGizmos_Icons", expectedChecked: false);
        var iconsOff = Shot(view, directory, "3_grid-on_icons-off.png");

        Toggle(app, "SceneViewGizmos_Grid", expectedChecked: false);
        var bothOff = Shot(view, directory, "4_grid-off_icons-off.png");

        Assert.True(Differences(allOn, gridOff) > 200, "Grid を切っても Scene View の画像が変わらない");
        Assert.True(Differences(allOn, iconsOff) > 20, "Icons を切っても Scene View の画像が変わらない");
        Assert.True(Differences(gridOff, bothOff) > 20, "Grid と Icons を切った画像が、Grid だけを切った画像と同じ");
    }

    private static void Toggle(EditorApp app, string automationId, bool expectedChecked)
    {
        var menu = app.FindElementAnywhere("SceneViewGizmosMenu") ?? throw new InvalidOperationException("Gizmos メニューが無い");
        // 項目はメニューを開いたときだけ UI Automation の木に出る。出るまで、開き直しながら待つ。
        AutomationElement? item = null;
        var deadline = DateTime.UtcNow + TimeSpan.FromSeconds(20);
        while (item is null && DateTime.UtcNow < deadline)
        {
            menu.Patterns.ExpandCollapse.Pattern.Expand();
            item = app.WaitForElementAnywhere(automationId, TimeSpan.FromSeconds(2));
        }
        if (item is null)
        {
            throw new InvalidOperationException(automationId + " が無い");
        }
        item.Patterns.Toggle.Pattern.Toggle();
        var state = item.Patterns.Toggle.Pattern.ToggleState.Value;
        menu.Patterns.ExpandCollapse.Pattern.Collapse();
        Assert.Equal(expectedChecked ? ToggleState.On : ToggleState.Off, state);
        Thread.Sleep(s_settle);
    }

    [System.Runtime.InteropServices.DllImport("user32.dll")]
    private static extern bool PrintWindow(IntPtr hwnd, IntPtr hdc, uint flags);

    // Scene View の子ウィンドウだけを、自分の窓の内容として書き出す（PrintWindow。PW_RENDERFULLCONTENT）。
    // 画面のコピーは、ほかの窓（同時に動く別のテスト）が前に出ると映り込むため使わない。
    private static System.Drawing.Bitmap Shot(SceneViewElements view, string directory, string name)
    {
        Thread.Sleep(s_settle);
        var child = view.WaitForChildWindow();
        var rect = NativeWindows.GetScreenRect(child);
        var bitmap = new System.Drawing.Bitmap(rect.Width, rect.Height);
        using (var graphics = System.Drawing.Graphics.FromImage(bitmap))
        {
            var hdc = graphics.GetHdc();
            try
            {
                PrintWindow(child, hdc, 2);
            }
            finally
            {
                graphics.ReleaseHdc(hdc);
            }
        }
        bitmap.Save(Path.Combine(directory, name), System.Drawing.Imaging.ImageFormat.Png);
        return bitmap;
    }

    // 画素の違いの数。左上の Stats 窓（FPS などの数字が毎フレーム変わる）は数えない。
    private static int Differences(System.Drawing.Bitmap a, System.Drawing.Bitmap b)
    {
        var count = 0;
        for (var y = 0; y < Math.Min(a.Height, b.Height); y += 1)
        {
            for (var x = 0; x < Math.Min(a.Width, b.Width); x += 1)
            {
                if (x < 140 && y < 90)
                {
                    continue;
                }
                var (p, q) = (a.GetPixel(x, y), b.GetPixel(x, y));
                if (Math.Abs(p.R - q.R) + Math.Abs(p.G - q.G) + Math.Abs(p.B - q.B) > 12)
                {
                    count++;
                }
            }
        }
        return count;
    }
}
