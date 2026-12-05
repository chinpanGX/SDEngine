using System.IO;
using FlaUI.Core.AutomationElements;
using FlaUI.Core.Definitions;
using FlaUI.Core.Tools;
using SDEngine.Editor.UiTests.SceneView;
using Xunit;

namespace SDEngine.Editor.UiTests;

// Project のアイコンの大きさ（L2）: スライダーの値を変えると一覧のアイコンの大きさが変わり、左端では 1 行に 1 アセットの一覧になる。
// 値は設定のフォルダに残り、エディタを起動し直しても同じになる。
// 操作は UI Automation の RangeValue パターンだけで行い、本物のマウスとキーボードは使わない。
public class ProjectIconSizeUiTests
{
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(20);

    [DesktopFact]
    public void SliderChangesIconSizeAndPersistsAcrossRestart()
    {
        // 窓の書き出しの大きさを物理ピクセルにそろえる。UI 自動化の要素を読む前に呼ぶ。
        NativeWindows.EnsureDpiAware();
        using var settings = TempFolder.Create();
        var shots = Path.Combine(BuildOutput.RepositoryRoot, "Build", "TestResults", "project-icon-size");
        Directory.CreateDirectory(shots);

        using (var editor = EditorApp.Launch(settings.Path))
        {
            var slider = Slider(editor);
            Assert.Equal(64, slider.Value.Value);
            Assert.Equal(32, slider.Minimum.Value);
            Assert.Equal(96, slider.Maximum.Value);
            var normal = WaitFor(() => FirstIconHeight(editor), height => height > 0, "一覧にアイコンが出ない");

            slider.SetValue(96);
            var large = WaitFor(() => FirstIconHeight(editor), height => height > normal, "96 px でアイコンが大きくならない");
            Assert.True(SomeItemsShareARow(editor), "アイコンの表示なのに、1 行に 1 アセットで並んでいる");
            Shot(editor, shots, "1_96px.png");

            slider.SetValue(48);
            WaitFor(() => FirstIconHeight(editor), height => height > 0 && height < normal, "48 px でアイコンが小さくならない");
            Assert.True(normal < large);
            Shot(editor, shots, "2_48px.png");

            // 左端: 1 行に 1 アセットの一覧。
            slider.SetValue(32);
            WaitFor(() => ItemsAreOnePerRow(editor), onePerRow => onePerRow, "左端で 1 行に 1 アセットの一覧にならない");
            Shot(editor, shots, "3_list.png");
            editor.CloseNormally();
        }

        using var again = EditorApp.Launch(settings.Path);
        Assert.Equal(32, Slider(again).Value.Value);
        WaitFor(() => ItemsAreOnePerRow(again), onePerRow => onePerRow, "起動し直すと一覧の表示に戻らない");
        again.CloseNormally();
    }

    private static FlaUI.Core.Patterns.IRangeValuePattern Slider(EditorApp editor)
    {
        var slider = WaitFor(
            () => editor.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId("Project_IconSize")),
            found => found != null, "スライダー Project_IconSize が無い");
        return slider!.Patterns.RangeValue.Pattern;
    }

    private static AutomationElement[] Rows(EditorApp editor)
    {
        var list = editor.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId("Project_Items"));
        return list?.FindAllChildren(cf => cf.ByControlType(ControlType.ListItem)) ?? [];
    }

    // 先頭の項目のアイコンの高さ（px）。まだ出ていなければ 0。
    private static double FirstIconHeight(EditorApp editor)
    {
        var icon = Rows(editor).FirstOrDefault()?.FindFirstDescendant(cf => cf.ByAutomationId("ProjectItemIcon"));
        return icon is null ? 0 : icon.BoundingRectangle.Height;
    }

    // 項目の上端がすべて違う（1 行に 1 つずつ並んでいる）。
    private static bool ItemsAreOnePerRow(EditorApp editor)
    {
        var tops = Rows(editor).Select(row => row.BoundingRectangle.Top).ToList();
        return tops.Count >= 2 && tops.Distinct().Count() == tops.Count;
    }

    private static bool SomeItemsShareARow(EditorApp editor)
    {
        var tops = Rows(editor).Select(row => row.BoundingRectangle.Top).ToList();
        return tops.Count >= 2 && tops.Distinct().Count() < tops.Count;
    }

    [System.Runtime.InteropServices.DllImport("user32.dll")]
    private static extern bool PrintWindow(IntPtr hwnd, IntPtr hdc, uint flags);

    // エディタの窓を、自分の窓の内容として書き出す（PrintWindow。PW_RENDERFULLCONTENT）。人が見る証拠で、合否には使わない。
    // 画面のコピーは、ほかの窓が前に出ると映り込むため使わない。
    private static void Shot(EditorApp editor, string directory, string name)
    {
        var window = editor.MainWindow.Properties.NativeWindowHandle.Value;
        var rect = NativeWindows.GetScreenRect(window);
        using var bitmap = new System.Drawing.Bitmap(rect.Width, rect.Height);
        using (var graphics = System.Drawing.Graphics.FromImage(bitmap))
        {
            var hdc = graphics.GetHdc();
            try
            {
                PrintWindow(window, hdc, 2);
            }
            finally
            {
                graphics.ReleaseHdc(hdc);
            }
        }
        bitmap.Save(Path.Combine(directory, name), System.Drawing.Imaging.ImageFormat.Png);
    }

    private static T WaitFor<T>(Func<T> read, Func<T, bool> until, string message)
    {
        var result = Retry.While(read, value => !until(value), s_wait, TimeSpan.FromMilliseconds(100), throwOnTimeout: false, ignoreException: true);
        Assert.True(result.Success, message);
        return result.Result!;
    }
}
