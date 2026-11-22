namespace SDEngine.Editor.Core.Shell;

/// <summary>
/// 最上位の 7 つ（File / Edit / Assets / GameObject / Component / Window / Help。S-01）と中の項目。
/// Assets、GameObject、Component は、FR-PRJ、FR-HIE-03、FR-INS-04 で項目を足す。
/// Window の登録したパネルの一覧は FR-EDT-11 で足す。
/// </summary>
public sealed class MainMenuViewModel
{
    private MainMenuViewModel(IReadOnlyList<MenuItemViewModel> items)
    {
        Items = items;
    }

    public IReadOnlyList<MenuItemViewModel> Items { get; }

    public static MainMenuViewModel Create(IShellCommands commands)
    {
        return new MainMenuViewModel(
        [
            new MenuItemViewModel("File", children:
            [
                new MenuItemViewModel("Save", commands.Save, "Ctrl+S"),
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
            new MenuItemViewModel("GameObject"),
            new MenuItemViewModel("Component"),
            new MenuItemViewModel("Window", children:
            [
                new MenuItemViewModel("Rendering Debugger", commands.OpenRenderingDebugger),
            ]),
            new MenuItemViewModel("Help", children:
            [
                new MenuItemViewModel("About", commands.About),
            ]),
        ]);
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
