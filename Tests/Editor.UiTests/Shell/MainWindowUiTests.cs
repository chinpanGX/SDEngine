using FlaUI.Core.AutomationElements;
using FlaUI.Core.Definitions;
using FlaUI.Core.Tools;
using SDEngine.Editor.UiTests.SceneView;
using Xunit;

namespace SDEngine.Editor.UiTests.Shell;

// メニュー・ツールバー・ステータスバーの補助:XAML の結び付けの確認。本物の Editor.exe を起動する（L2）。
public class MainWindowUiTests
{
    private static readonly string[] s_menus = ["File", "Edit", "Assets", "GameObject", "Window", "Help"];

    [DesktopFact]
    public void SixMenusAndToolbarButtonsAreFoundAndMoveButtonSelectsOnlyMove()
    {
        using var settings = TempFolder.Create();
        using var app = EditorApp.Launch(settings.Path);
        var window = app.MainWindow;

        var mainMenu = window.FindFirstDescendant(cf => cf.ByAutomationId("MainMenu"));
        Assert.NotNull(mainMenu);
        Assert.Equal(
            s_menus.Select(menu => $"Menu.{menu}"),
            mainMenu.FindAllChildren(cf => cf.ByControlType(ControlType.MenuItem)).Select(item => item.AutomationId));

        string[] tools = ["Hand", "Move", "Rotate", "Scale"];
        foreach (var tool in tools)
        {
            Assert.NotNull(window.FindFirstDescendant(cf => cf.ByAutomationId($"Tool.{tool}")));
        }
        foreach (var id in new[] { "Pivot.Pivot", "Pivot.Center", "Space.Global", "Space.Local", "Playback.Play", "Playback.Pause", "Playback.Step", "Playback.TimeScale" })
        {
            Assert.NotNull(window.FindFirstDescendant(cf => cf.ByAutomationId(id)));
        }
        // ツールバーに Layers ボタンは置かない。
        Assert.Null(window.FindFirstDescendant(cf => cf.ByAutomationId("MainToolbar"))!.FindFirstDescendant(cf => cf.ByName("Layers")));

        // 既定は Move。ボタンを押すと、そのボタンだけが選ばれ、Command が ToolState も変える。
        // 表示（IsChecked）は、Command が走らなくても RadioButton の組の動きだけで変わる。そこで、押したあとに、押す前のツールのショートカットを送る。
        // ショートカットは ToolState が変わるときだけ表示を戻すので、Command が走っていなければ、表示は押したボタンのまま残って失敗する。
        var hwnd = window.Properties.NativeWindowHandle.Value;
        Press(window, hwnd, "Rotate");
        WaitForOnly(window, tools, "Rotate");
        PostKey(hwnd, 'W');
        WaitForOnly(window, tools, "Move");

        PostKey(hwnd, 'E');
        WaitForOnly(window, tools, "Rotate");
        Press(window, hwnd, "Move");
        WaitForOnly(window, tools, "Move");
        PostKey(hwnd, 'E');
        WaitForOnly(window, tools, "Rotate");

        foreach (var id in new[] { "Status.LatestLog", "Status.Connection", "Status.Gpu", "Status.Cpu", "Status.DebugLayer" })
        {
            Assert.NotNull(window.FindFirstDescendant(cf => cf.ByAutomationId(id)));
        }
        app.CloseNormally();
    }

    // ボタンを、利用者が押すのと同じ道（ButtonBase の Click。Command が走る）で押す: UIA でフォーカスを置き、窓へ Space の WM_KEYDOWN / WM_KEYUP を直接送る。
    // UIA の SelectionItem.Select() は IsChecked を立てるだけで Command を通らない。WM_LBUTTONDOWN は、WPF がボタンの状態を GetKeyState で見るので Click にならない。
    private static void Press(Window window, IntPtr hwnd, string tool)
    {
        window.FindFirstDescendant(cf => cf.ByAutomationId($"Tool.{tool}"))!.Focus(); // 本物の入力: ボタンをキーの届け先にするための UIA の SetFocus（カーソルは動かさない。窓は --no-activate で前面に出さない）
        PostKey(hwnd, ' ');
    }

    private static void PostKey(IntPtr hwnd, int virtualKey)
    {
        NativeWindows.PostKeyDown(hwnd, virtualKey);
        NativeWindows.PostKeyUp(hwnd, virtualKey);
    }

    private static void WaitForOnly(Window window, string[] tools, string expected)
    {
        var result = Retry.WhileFalse(
            () => tools.All(tool => window.FindFirstDescendant(cf => cf.ByAutomationId($"Tool.{tool}"))!.AsRadioButton().IsChecked == (tool == expected)),
            TimeSpan.FromSeconds(5));
        Assert.True(result.Success, $"5 秒以内に {expected} だけが選ばれた状態にならなかった");
    }
}
