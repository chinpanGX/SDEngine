using SDEngine.Editor.Core.Layout;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Shell;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Shell;

// 受け入れ条件 1（FR-EDT-05）
public sealed class MainMenuViewModelTests
{
    [Fact]
    public void TopLevelMenusAreTheSevenOfS01()
    {
        var menu = MainMenuViewModel.Create(new FakeShellCommands(), FakeShellCommands.SamplePanels);
        Assert.Equal(["File", "Edit", "Assets", "GameObject", "Component", "Window", "Help"],
                     menu.Items.Select(item => item.Header));
    }

    [Fact]
    public void EveryLeafMenuItemHasACommandThatReachesItsService()
    {
        var commands = new FakeShellCommands();
        foreach (var leaf in MainMenuViewModel.Create(commands, FakeShellCommands.SamplePanels).Leaves())
        {
            Assert.NotNull(leaf.Command);
            leaf.Command.Execute(null);
        }
        Assert.Equal(commands.ExpectedCalls, commands.Calls);
    }

    [Fact]
    public void SaveShowsCtrlS()
    {
        var save = MainMenuViewModel.Create(new FakeShellCommands(), FakeShellCommands.SamplePanels).Leaves().Single(leaf => leaf.Header == "Save");
        Assert.Equal("Ctrl+S", save.InputGestureText);
    }

    [Fact]
    public void UnavailableShellCommandsCannotExecute()
    {
        foreach (var leaf in MainMenuViewModel.Create(new UnavailableShellCommands(), FakeShellCommands.SamplePanels).Leaves())
        {
            Assert.False(leaf.Command!.CanExecute(null), leaf.Header);
        }
    }

    // FR-EDT-11: Window メニューに、登録したパネルがタイトルで並ぶ
    [Fact]
    public void WindowMenuListsTheRegisteredPanels()
    {
        var registry = EditorRegistry.Scan([typeof(PanelIds).Assembly]);
        var window = MainMenuViewModel.Create(new FakeShellCommands(), registry.Panels).Items.Single(item => item.Header == "Window");
        Assert.Equal(registry.Panels.Select(panel => panel.Title), window.Children.Select(item => item.Header));
        Assert.Equal(PanelIds.All.Count, window.Children.Count);
    }
}

// FR-EDT-08: Edit メニューの Undo / Redo が UndoCommands につながる
public sealed class EditMenuUndoTests
{
    private sealed class UndoShellCommands(UndoCommands undo) : UnavailableShellCommands
    {
        public override System.Windows.Input.ICommand Undo { get; } = undo.UndoCommand;

        public override System.Windows.Input.ICommand Redo { get; } = undo.RedoCommand;
    }

    [Fact]
    public void EditMenuUndoAndRedoCallTheUndoStack()
    {
        var stack = new UndoStack();
        var log = new List<string>();
        stack.Execute(new Tests.Undo.RecordingCommand(log, "edit"));
        var menu = MainMenuViewModel.Create(new UndoShellCommands(new UndoCommands(stack, new Tests.Undo.FakeCommitter(() => { }))), []);
        var edit = menu.Items.Single(item => item.Header == "Edit");
        var undo = edit.Children.Single(item => item.Header == "Undo");
        var redo = edit.Children.Single(item => item.Header == "Redo");
        Assert.True(undo.Command!.CanExecute(null));
        Assert.False(redo.Command!.CanExecute(null));
        undo.Command.Execute(null);
        Assert.True(redo.Command.CanExecute(null));
        redo.Command.Execute(null);
        Assert.Equal(["do edit", "undo edit", "do edit"], log);
    }
}
