using System.Globalization;
using FlaUI.Core.AutomationElements;
using Xunit;

namespace SDEngine.Editor.UiTests.SceneView;

// 試し再生の小さな窓（L2。UI 自動化）。Particle System を選ぶと窓が出て、選択を外すと消える。
// 利用者の入力を奪わないため、ボタンは UI Automation の Invoke、Scene View のクリックは子ウィンドウへの PostMessage で行う。
// GPU もデスクトップも要る（無いときは理由付きで SKIP）。
public sealed class ParticlePreviewUiTests
{
    private const string Scene = "Tests/Scenes/particle_inspector.scene";
    private const string Window = "ParticlePreview";

    private static readonly TimeSpan s_timeout = TimeSpan.FromSeconds(10);

    [GpuDesktopFact]
    public void TheWindow_FollowsTheSelection()
    {
        using var app = EditorApp.LaunchWithGpuRuntimeAndScene(Scene, select: "Particles");
        var view = SceneViewElements.Open(app);
        view.WaitForStatus("attach=1;detach=0");
        var child = view.WaitForChildWindow();

        WaitUntil(() => Find(app, Window) is not null, "Particle System を選ぶと、窓が出る");
        var window = Find(app, Window)!;
        var host = app.FindElementAnywhere("SceneViewHost")!.BoundingRectangle;
        var bounds = window.BoundingRectangle;
        Assert.True(host.Contains(bounds), $"窓（{bounds}）が Scene View（{host}）の中に無い");

        var start = Time(app);
        WaitUntil(() => Time(app) > start, "再生中は、時刻が増える");
        AssertDrawnInFront(app, bounds);

        Invoke(app, "ParticlePreview.Pause");
        var paused = WaitForSteadyTime(app);
        Thread.Sleep(500);
        Assert.Equal(paused, Time(app));

        Invoke(app, "ParticlePreview.Play");
        WaitUntil(() => Time(app) > paused, "Play で、続きから時刻が増える");

        // 左下の何も無い所をクリックして、選択を外す。中央のギズモと、右下の小さな窓を避ける。
        var rect = NativeWindows.GetScreenRect(child);
        var (x, y) = (rect.Width / 8, rect.Height * 7 / 8);
        NativeWindows.PostMouse(child, 0x0201, x, y, 0x0001);
        NativeWindows.PostMouse(child, 0x0202, x, y);
        WaitUntil(() => Find(app, Window) is null, "選択を外すと、窓が消える");

        app.CloseNormally();
    }

    // 隠した子ウィンドウの要素は、大きさ 0 で UI Automation の木に残る場合がある。画面に出ているものだけを数える。
    private static AutomationElement? Find(EditorApp app, string automationId)
    {
        var found = app.FindElementAnywhere(automationId);
        return found is not null && !found.Properties.IsOffscreen.ValueOrDefault && !found.BoundingRectangle.IsEmpty ? found : null;
    }

    private static double Time(EditorApp app)
    {
        var text = Find(app, "ParticlePreview.Time")?.Name ?? throw new InvalidOperationException("時刻の文字が無い");
        return double.Parse(text, CultureInfo.InvariantCulture);
    }

    private static void Invoke(EditorApp app, string automationId)
    {
        var button = Find(app, automationId) ?? throw new InvalidOperationException(automationId + " が無い");
        button.Patterns.Invoke.Pattern.Invoke();
    }

    // Pause の命令がランタイムに届き、最後の知らせが戻るまで、時刻は少し進む。続けて読んだ 2 つが同じになるまで待つ。
    private static double WaitForSteadyTime(EditorApp app)
    {
        var deadline = DateTime.UtcNow + s_timeout;
        var last = Time(app);
        while (DateTime.UtcNow < deadline)
        {
            Thread.Sleep(400);
            var now = Time(app);
            if (now == last)
            {
                return now;
            }
            last = now;
        }
        throw new TimeoutException("Pause のあとも、時刻が増え続けた");
    }

    [System.Runtime.InteropServices.DllImport("user32.dll")]
    private static extern bool PrintWindow(IntPtr hwnd, IntPtr hdc, uint flags);

    // 窓がランタイムの絵の下に隠れていないこと。エディタの窓を、自分の窓の内容として書き出し（PrintWindow。PW_RENDERFULLCONTENT）、
    // 小さな窓の余白の画素が、パネルの背景の色であることを確かめる。画面のコピーは、ほかの窓が前に出ると映り込むため使わない。
    private static void AssertDrawnInFront(EditorApp app, System.Drawing.Rectangle bounds)
    {
        var main = app.MainWindow.Properties.NativeWindowHandle.Value;
        var rect = NativeWindows.GetScreenRect(main);
        using var bitmap = new System.Drawing.Bitmap(rect.Width, rect.Height);
        using (var graphics = System.Drawing.Graphics.FromImage(bitmap))
        {
            var hdc = graphics.GetHdc();
            try
            {
                PrintWindow(main, hdc, 2);
            }
            finally
            {
                graphics.ReleaseHdc(hdc);
            }
        }
        var directory = Path.Combine(BuildOutput.BuildRoot, "TestResults", "particle-preview");
        Directory.CreateDirectory(directory);
        bitmap.Save(Path.Combine(directory, "window.png"), System.Drawing.Imaging.ImageFormat.Png);

        // PrintWindow の絵の原点は、枠を含む窓の左上。
        var background = System.Drawing.Color.FromArgb(0x38, 0x38, 0x38);
        foreach (var (dx, dy) in new[] { (3, 3), (bounds.Width - 4, 3), (3, bounds.Height - 4), (bounds.Width - 4, bounds.Height - 4) })
        {
            var pixel = bitmap.GetPixel(bounds.Left + dx - rect.Left, bounds.Top + dy - rect.Top);
            Assert.True(
                Math.Abs(pixel.R - background.R) + Math.Abs(pixel.G - background.G) + Math.Abs(pixel.B - background.B) <= 6,
                $"窓の余白（{dx}, {dy}）の色が {pixel}。パネルの背景の色でない（ランタイムの絵の下に隠れている）");
        }
    }

    private static void WaitUntil(Func<bool> condition, string description)
    {
        var deadline = DateTime.UtcNow + s_timeout;
        while (DateTime.UtcNow < deadline)
        {
            if (condition())
            {
                return;
            }
            Thread.Sleep(50);
        }
        throw new TimeoutException($"{s_timeout.TotalSeconds} 秒以内に、次にならなかった: {description}");
    }
}
