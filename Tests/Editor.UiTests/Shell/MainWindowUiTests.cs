using FlaUI.Core.AutomationElements;
using Xunit;

namespace SDEngine.Editor.UiTests.Shell;

// FR-EDT-05 の補助: XAML の結び付けの確認（受け入れ条件には足さない）。本物の Editor.exe を起動する（L2）。
public class MainWindowUiTests
{
    private static readonly string[] s_menus = ["File", "Edit", "Assets", "GameObject", "Component", "Window", "Help"];

    [DesktopFact]
    public void SevenMenusAndToolbarButtonsAreFoundAndMoveButtonSelectsOnlyMove()
    {
        using var settings = TempFolder.Create();
        using var app = EditorApp.Launch(settings.Path);
        var window = app.MainWindow;

        foreach (var menu in s_menus)
        {
            Assert.NotNull(window.FindFirstDescendant(cf => cf.ByAutomationId($"Menu.{menu}")));
        }

        string[] tools = ["Hand", "Move", "Rotate", "Scale"];
        foreach (var tool in tools)
        {
            Assert.NotNull(window.FindFirstDescendant(cf => cf.ByAutomationId($"Tool.{tool}")));
        }
        foreach (var id in new[] { "Pivot.Pivot", "Pivot.Center", "Space.Global", "Space.Local", "Playback.Play", "Playback.Pause", "Playback.Step" })
        {
            Assert.NotNull(window.FindFirstDescendant(cf => cf.ByAutomationId(id)));
        }

        // 既定は Move。Rotate を押すと Rotate だけが選ばれる。
        var rotate = window.FindFirstDescendant(cf => cf.ByAutomationId("Tool.Rotate"))!.AsRadioButton();
        rotate.Patterns.SelectionItem.Pattern.Select(); // UIA の操作。合成マウス入力は、入力が塞がれた環境で SendInput が拒否されるため使わない
        foreach (var tool in tools)
        {
            var radio = window.FindFirstDescendant(cf => cf.ByAutomationId($"Tool.{tool}"))!.AsRadioButton();
            Assert.Equal(tool == "Rotate", radio.IsChecked);
        }

        var move = window.FindFirstDescendant(cf => cf.ByAutomationId("Tool.Move"))!.AsRadioButton();
        move.Patterns.SelectionItem.Pattern.Select();
        foreach (var tool in tools)
        {
            var radio = window.FindFirstDescendant(cf => cf.ByAutomationId($"Tool.{tool}"))!.AsRadioButton();
            Assert.Equal(tool == "Move", radio.IsChecked);
        }

        Assert.NotNull(window.FindFirstDescendant(cf => cf.ByAutomationId("Status.Connection")));
        app.CloseNormally();
    }
}
