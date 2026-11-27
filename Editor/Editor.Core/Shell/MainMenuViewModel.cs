using SDEngine.Editor.Core.Layout;
using SDEngine.Editor.Core.Registration;

namespace SDEngine.Editor.Core.Shell;

/// <summary>
/// 最上位の 7 つ（File / Edit / Assets / GameObject / Component / Window / Help。S-01）と中の項目。
/// Assets、Component は、FR-PRJ、FR-INS-04 で項目を足す。GameObject は、作成メニュー（FR-HIE-03）の項目を並べる。
/// Window には、登録したパネル（FR-EDT-11）を並べる。
/// </summary>
public sealed class MainMenuViewModel
{
    private MainMenuViewModel(IReadOnlyList<MenuItemViewModel> items)
    {
        Items = items;
    }

    public IReadOnlyList<MenuItemViewModel> Items { get; }

    /// <param name="panels">登録したパネル（<see cref="EditorRegistry.Panels"/>）。Window メニューに、この順で並べる。</param>
    /// <param name="gameObjectItems">GameObject メニューの項目（Hierarchy の作成メニューと同じもの。<see cref="Hierarchy.CreateMenuViewModel.Items"/>）。無ければ空。</param>
    public static MainMenuViewModel Create(
        IShellCommands commands, IReadOnlyList<PanelRegistration> panels, IReadOnlyList<MenuItemViewModel>? gameObjectItems = null)
    {
        return new MainMenuViewModel(
        [
            new MenuItemViewModel("File", children:
            [
                new MenuItemViewModel("New Scene", commands.NewScene, "Ctrl+N"),
                new MenuItemViewModel("Open Scene", commands.OpenScene, "Ctrl+O"),
                new MenuItemViewModel("Save", commands.Save, "Ctrl+S"),
                new MenuItemViewModel("Save As", commands.SaveAs, "Ctrl+Shift+S"),
                new MenuItemViewModel("Exit", commands.Exit),
            ]),
            new MenuItemViewModel("Edit", children:
            [
                new MenuItemViewModel("Undo", commands.Undo, "Ctrl+Z"),
                new MenuItemViewModel("Redo", commands.Redo, "Ctrl+Y"),
                new MenuItemViewModel("Duplicate", commands.Duplicate, "Ctrl+D"),
                new MenuItemViewModel("Delete", commands.Delete, "Delete"),
                new MenuItemViewModel("Rename", commands.Rename, "F2"),
            ]),
            new MenuItemViewModel("Assets"),
            new MenuItemViewModel("GameObject", children: gameObjectItems),
            new MenuItemViewModel("Component"),
            new MenuItemViewModel("Window", children:
            [
                .. panels.Where(panel => panel.Id != PanelIds.Lighting).Select(panel => CreatePanelItem(commands, panel)),
                // Lighting は Window > Rendering の下に置く。
                new MenuItemViewModel("Rendering", children:
                    [.. panels.Where(panel => panel.Id == PanelIds.Lighting).Select(panel => CreatePanelItem(commands, panel))]),
            ]),
            new MenuItemViewModel("Help", children:
            [
                new MenuItemViewModel("About", commands.About),
            ]),
        ]);
    }

    // Rendering Debugger は、下段のタブのほかに別ウィンドウでも開ける（Q-DBG-06）ので、専用のコマンドにつなぐ。
    private static MenuItemViewModel CreatePanelItem(IShellCommands commands, PanelRegistration panel)
    {
        var command = panel.Id == PanelIds.RenderingDebugger ? commands.OpenRenderingDebugger : commands.OpenPanel(panel.Id);
        return new MenuItemViewModel(panel.Title, command);
    }

    /// <summary>子の無い項目（コマンドにつながる項目）を、メニューの順に返す。</summary>
    public IEnumerable<MenuItemViewModel> Leaves()
    {
        return Items.SelectMany(Collect);
    }

    private static IEnumerable<MenuItemViewModel> Collect(MenuItemViewModel item)
    {
        if (item.Children.Count == 0)
        {
            return item.Command is null ? [] : [item];
        }
        return item.Children.SelectMany(Collect);
    }
}
