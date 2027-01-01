using FlaUI.Core.AutomationElements;
using FlaUI.Core.Definitions;
using SDEngine.Editor.UiTests.SceneView;
using Xunit;

namespace SDEngine.Editor.UiTests;

// Project の木と一覧の見た目（L2）: 子を持つフォルダには開閉の矢印があり、木と一覧のどの項目にも種類のアイコンが出る。
// 本物の Editor.exe をデモのシーンで起動し（ランタイムは起動しない）、リポジトリの Assets/ を読んだ結果を UI Automation で確かめる。
// アイコンの UI Automation の名前は種類（木は Folder、一覧は行の IconKey）。操作はパターンだけで行い、本物のマウスは使わない。
public class ProjectUiTests
{
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(20);

    [DesktopFact]
    public void TheTreeShowsExpanderArrows_AndEveryItemShowsItsKindIcon()
    {
        using var editor = EditorApp.Launch(testScene: "Samples/Demo/Assets/Scenes/demo_outdoor.scene");
        var tree = editor.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId("Project_Tree"));
        Assert.NotNull(tree);

        // 根（Assets）は最初から開いていて、子のフォルダが並ぶ。
        var root = TreeItem(tree, "Assets");
        Assert.True(HasArrow(root), "子を持つ根のフォルダに開閉の矢印が無い");
        Assert.Equal(ExpandCollapseState.Expanded, root.Patterns.ExpandCollapse.Pattern.ExpandCollapseState.ValueOrDefault);
        Assert.True(HasArrow(TreeItem(root, "Characters")), "子を持つフォルダに開閉の矢印が無い");
        var scenes = TreeItem(root, "Scenes");
        Assert.False(HasArrow(scenes), "子の無いフォルダに開閉の矢印がある");
        var folders = root.FindAllChildren(cf => cf.ByControlType(ControlType.TreeItem));
        Assert.True(folders.Length >= 5, $"根の下のフォルダが少ない: {folders.Length}");
        foreach (var folder in folders.Append(root))
        {
            Assert.Equal("Folder", folder.FindFirstChild(cf => cf.ByAutomationId("ProjectTreeIcon"))?.Name);
        }

        // 一覧: 根では、子のフォルダと、種類の決まらないファイルが出る。
        var list = editor.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId("Project_Items"));
        Assert.NotNull(list);
        var rootIcons = ItemIcons(list, icons => icons.Contains("Folder"));
        Assert.Equal(folders.Length, rootIcons.Count(icon => icon == "Folder"));
        Assert.Contains("Generic", rootIcons);

        // 木でフォルダを選ぶと、一覧がその中身になり、アセットの種類ごとのアイコンが出る。
        scenes.Patterns.SelectionItem.Pattern.Select();
        var sceneIcons = ItemIcons(list, icons => icons.Contains("Scene"));
        Assert.Equal(
            [
                "AnimatorController",
                "Material", "PhysicsMaterial", "PhysicsMaterial",
                "Scene", "Scene", "Scene", "Scene", "Scene", "Scene", "Scene", "Scene", "Scene", "Scene", "Scene",
                "Scene", "Scene", "Scene",
                "VolumeProfile",
            ],
            sceneIcons.Order());
        editor.CloseNormally();
    }

    [DesktopFact]
    public void SelectingScriptInTheTypeFilter_ShowsOnlyScripts()
    {
        using var editor = EditorApp.Launch(testScene: "Samples/Demo/Assets/Scenes/demo_outdoor.scene");
        var list = editor.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId("Project_Items"));
        Assert.NotNull(list);
        ItemIcons(list, icons => icons.Any(icon => icon != "Script"));

        var script = OpenTypeFilterItem(editor, "Project_TypeFilter:Script");
        script.Patterns.Toggle.Pattern.Toggle();

        Assert.Equal(ToggleState.On, script.Patterns.Toggle.Pattern.ToggleState.Value);
        var search = editor.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId("Project_Search"));
        Assert.NotNull(search);
        Assert.Equal("t:Script", search.Patterns.Value.Pattern.Value.Value);
        ItemIcons(list, icons => icons.All(icon => icon == "Script"));
        // メニューが開いたままだと、窓への Close が効かない。Esc の WM_KEYDOWN を送って、先にメニューを閉じる。
        const int escape = 0x1B;
        NativeWindows.PostKeyDown(editor.MainWindow.Properties.NativeWindowHandle.Value, escape);
        editor.CloseNormally();
    }

    // 窓が前面でないとメニューが閉じることがあるので、項目が見つかるまでボタンを押し直す。
    private static AutomationElement OpenTypeFilterItem(EditorApp editor, string automationId)
    {
        var button = editor.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId("Project_TypeFilter"));
        Assert.NotNull(button);
        AutomationElement? item = null;
        var deadline = DateTime.UtcNow + s_wait;
        while (item is null && DateTime.UtcNow < deadline)
        {
            button.Patterns.Invoke.Pattern.Invoke();
            item = editor.WaitForElementAnywhere(automationId, TimeSpan.FromSeconds(2));
        }
        Assert.True(item is not null, $"型のフィルタの項目が無い: {automationId}");
        return item;
    }

    private static AutomationElement TreeItem(AutomationElement parent, string name)
    {
        var item = parent.FindFirstChild(cf => cf.ByControlType(ControlType.TreeItem).And(cf.ByName(name)));
        Assert.True(item != null, $"木の項目が無い: {name}");
        return item;
    }

    private static bool HasArrow(AutomationElement treeItem)
    {
        var arrow = treeItem.FindFirstChild(cf => cf.ByControlType(ControlType.Button));
        return arrow != null && !arrow.Properties.IsOffscreen.ValueOrDefault && !arrow.BoundingRectangle.IsEmpty;
    }

    // 一覧の各行のアイコンの種類。条件に合うまで待ち、どの行にもアイコンが出ていることを確かめてから返す。
    private static List<string> ItemIcons(AutomationElement list, Func<List<string>, bool> until)
    {
        var deadline = DateTime.UtcNow + s_wait;
        while (true)
        {
            var rows = list.FindAllChildren(cf => cf.ByControlType(ControlType.ListItem));
            var icons = rows.Select(row => row.FindFirstDescendant(cf => cf.ByAutomationId("ProjectItemIcon")))
                .Where(icon => icon != null && !icon.BoundingRectangle.IsEmpty)
                .Select(icon => icon!.Name)
                .ToList();
            if (rows.Length > 0 && icons.Count == rows.Length && icons.All(icon => icon.Length > 0) && until(icons))
            {
                return icons;
            }
            Assert.True(DateTime.UtcNow < deadline, $"一覧にアセットが出ない（行 {rows.Length}、アイコン {string.Join(",", icons)}）");
            Thread.Sleep(100);
        }
    }
}
