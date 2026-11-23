using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using AvalonDock;
using AvalonDock.Layout;

namespace SDEngine.Editor.Shell;

/// <summary>
/// UI テスト用の入口（<c>--test-dock-hook</c> を付けて起動したときだけ付く）。ドッキングの変更（フロート、再ドック、非表示、再表示）を、
/// マウスを使わずに起こす。UI 自動化の <c>ValuePattern</c> で、自動化 ID <c>TestDockHook</c> の欄へ <c>"float Scene"</c> のような
/// 「操作 パネルの ID」を書くと、その操作が AvalonDock の API（<c>Float</c>、<c>Dock</c>、<c>Hide</c>、<c>Show</c>）で実行される。
/// FlaUI の本物のマウス入力は、利用者の入力を奪うので使わない（FR-SV-01 の U-13）。
/// </summary>
internal static class TestDockHook
{
    public const string Argument = "--test-dock-hook";
    public const string AutomationId = "TestDockHook";

    public static bool IsRequested() => Environment.GetCommandLineArgs().Contains(Argument);

    public static TextBox Create(DockingManager manager)
    {
        var box = new TextBox { Height = 1, Opacity = 0 };
        AutomationProperties.SetAutomationId(box, AutomationId);
        box.TextChanged += (_, _) =>
        {
            var parts = box.Text.Split(' ', 2, StringSplitOptions.RemoveEmptyEntries);
            if (parts.Length == 2)
            {
                Run(manager, parts[0], parts[1]);
            }
        };
        return box;
    }

    private static void Run(DockingManager manager, string operation, string panelId)
    {
        var content = manager.Layout.Descendents().OfType<LayoutContent>().FirstOrDefault(item => item.ContentId == panelId);
        if (content is null)
        {
            return;
        }
        switch (operation)
        {
            case "float":
                content.Float();
                break;
            case "dock":
                content.Dock();
                break;
            case "hide" when content is LayoutAnchorable anchorable:
                anchorable.Hide();
                break;
            case "show" when content is LayoutAnchorable anchorable:
                anchorable.Show();
                break;
        }
        content.IsActive = true;
    }
}
