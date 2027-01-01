using SDEngine.Editor.Core.Layout;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Shell;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Shell;

// メインメニューの ViewModel
public sealed class MainMenuViewModelTests
{
    [Fact]
    public void TopLevelMenusAreTheSixMenus()
    {
        var menu = MainMenuViewModel.Create(new FakeShellCommands(), FakeShellCommands.SamplePanels);
        Assert.Equal(["File", "Edit", "Assets", "GameObject", "Window", "Help"],
                     menu.Items.Select(item => item.Header));
    }

    // 期待値は直書きする。メニューは AllItems から作るので、AllItems から取ると項目の欠けや順の誤りを見つけられない。
    [Fact]
    public void AssetsCreateListsTheProjectCreateItemsInOrder()
    {
        var assets = MainMenuViewModel.Create(new FakeShellCommands(), FakeShellCommands.SamplePanels).Items.Single(item => item.Header == "Assets");

        var create = Assert.Single(assets.Children);
        Assert.Equal("Create", create.Header);
        Assert.Equal(["Scene", "Volume Profile", "Material", "Script", "Input Manager", "Physics Manager", "Physics Material", "Animator Controller", "Avatar Mask", "Audio Mixer", "Project Settings", "Editor Build Settings"], create.Children.Select(item => item.Header));
        Assert.Equal(["Component", "System"], create.Children.Single(item => item.Header == "Script").Children.Select(item => item.Header));
    }

    [Fact]
    public void AssetsCreateItemsAreUnavailableBeforeAttach()
    {
        var assets = MainMenuViewModel.Create(new UnavailableShellCommands(), FakeShellCommands.SamplePanels).Items.Single(item => item.Header == "Assets");

        var create = Assert.Single(assets.Children);
        var leaves = create.Children.SelectMany(item => item.Children.Count == 0 ? [item] : item.Children).ToList();
        Assert.Equal(13, leaves.Count);
        Assert.All(leaves, leaf =>
        {
            Assert.NotNull(leaf.Command);
            Assert.False(leaf.Command.CanExecute(null), leaf.Header);
        });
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

    // File メニューは Unity と同じく New Scene、Open Scene、Save、Save As、Exit の順で、キーはそれぞれ Ctrl+N、Ctrl+O、Ctrl+S、Ctrl+Shift+S
    [Fact]
    public void FileMenuHasTheSceneItemsInUnityOrder_WithTheirKeys()
    {
        var file = MainMenuViewModel.Create(new FakeShellCommands(), FakeShellCommands.SamplePanels).Items.Single(item => item.Header == "File");

        Assert.Equal(["New Scene", "Open Scene", "Save", "Save As", "Exit"], file.Children.Select(item => item.Header));
        Assert.Equal(["Ctrl+N", "Ctrl+O", "Ctrl+S", "Ctrl+Shift+S", ""], file.Children.Select(item => item.InputGestureText));
    }

    [Fact]
    public void EditMenu_EndsWithClearAllPlayerPrefs()
    {
        var commands = new FakeShellCommands();
        var edit = MainMenuViewModel.Create(commands, FakeShellCommands.SamplePanels).Items.Single(item => item.Header == "Edit");

        var last = edit.Children[^1];
        Assert.Equal("Clear All PlayerPrefs", last.Header);
        last.Command!.Execute(null);
        Assert.Equal(["ClearAllPlayerPrefs"], commands.Calls);
    }

    [Fact]
    public void UnavailableShellCommandsCannotExecute()
    {
        foreach (var leaf in MainMenuViewModel.Create(new UnavailableShellCommands(), FakeShellCommands.SamplePanels).Leaves())
        {
            Assert.False(leaf.Command!.CanExecute(null), leaf.Header);
        }
    }

    // Window メニューに、登録したパネルがタイトルで並ぶ
    [Fact]
    public void WindowMenuListsTheRegisteredPanels()
    {
        var registry = EditorRegistry.Scan([typeof(PanelIds).Assembly]);
        var window = MainMenuViewModel.Create(new FakeShellCommands(), registry.Panels).Items.Single(item => item.Header == "Window");
        // Lighting は Window > Rendering の下（利用者の決定 2026-11-25）。ほかのパネルは Window の直下に並ぶ。
        var rendering = window.Children.Single(item => item.Header == "Rendering");
        Assert.Equal(["Lighting"], rendering.Children.Select(item => item.Header));
        var audio = window.Children.Single(item => item.Header == "Audio");
        // Animator は Window > Animation の下。Window の直下には無い。
        var animation = window.Children.Single(item => item.Header == "Animation");
        Assert.Equal(["Animator"], animation.Children.Select(item => item.Header));
        Assert.NotNull(animation.Children[0].Command);
        Assert.DoesNotContain(window.Children, item => item.Header == "Animator");
        var titles = window.Children.Where(item => item != rendering && item != audio && item != animation)
            .Concat(rendering.Children).Concat(audio.Children).Concat(animation.Children).Select(item => item.Header);
        Assert.Equal(registry.Panels.Select(panel => panel.Title).Order(), titles.Order());
        Assert.Equal(PanelIds.All.Count + 3, titles.Count());
    }

    // Audio Mixer は、Window の直下ではなく、Window > Audio の下に出る。
    [Fact]
    public void WindowMenu_OpensTheAudioMixer()
    {
        var registry = EditorRegistry.Scan([typeof(PanelIds).Assembly]);
        var commands = new FakeShellCommands();
        var window = MainMenuViewModel.Create(commands, registry.Panels).Items.Single(item => item.Header == "Window");

        var audio = window.Children.Single(item => item.Header == "Audio");

        var mixer = Assert.Single(audio.Children);
        Assert.Equal("Audio Mixer", mixer.Header);
        Assert.NotNull(mixer.Command);
        Assert.DoesNotContain(window.Children, item => item.Header == "Audio Mixer");
    }
}

// Edit メニューの Undo / Redo が UndoCommands につながる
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

// Edit メニューの Duplicate / Delete / Rename が Hierarchy のコマンドにつながる
public sealed class EditMenuHierarchyTests
{
    private sealed class HierarchyShellCommands : UnavailableShellCommands
    {
        private readonly ForwardingCommand _duplicate = new();
        private readonly ForwardingCommand _delete = new();
        private readonly ForwardingCommand _rename = new();

        public override System.Windows.Input.ICommand Duplicate => _duplicate;

        public override System.Windows.Input.ICommand Delete => _delete;

        public override System.Windows.Input.ICommand Rename => _rename;

        // WindowShellCommands.AttachHierarchy と同じつなぎ方
        public void AttachHierarchy(SDEngine.Editor.Core.Hierarchy.HierarchyCommands commands)
        {
            _duplicate.SetTarget(commands.Duplicate);
            _delete.SetTarget(commands.Delete);
            _rename.SetTarget(commands.Rename);
        }
    }

    [Fact]
    public void EditMenuDuplicateDeleteRenameReachTheHierarchyCommands()
    {
        var (document, ids) = TestScenes.Tree("Root(A,B)");
        var selection = new Core.Selection.SelectionService();
        var stack = new UndoStack();
        var hierarchy = new Core.Hierarchy.HierarchyViewModel(document, selection, stack);
        var shell = new HierarchyShellCommands();
        var menu = MainMenuViewModel.Create(shell, []);
        var edit = menu.Items.Single(item => item.Header == "Edit");
        var duplicate = edit.Children.Single(item => item.Header == "Duplicate").Command!;
        var delete = edit.Children.Single(item => item.Header == "Delete").Command!;
        var rename = edit.Children.Single(item => item.Header == "Rename").Command!;

        // つなぐ前は使えない
        Assert.False(duplicate.CanExecute(null));

        shell.AttachHierarchy(hierarchy.Commands!);

        // 選択が無いと使えない
        Assert.False(duplicate.CanExecute(null));
        Assert.False(delete.CanExecute(null));
        Assert.False(rename.CanExecute(null));

        selection.Set([ids["A"]], ids["A"]);
        Assert.True(duplicate.CanExecute(null));
        Assert.True(delete.CanExecute(null));
        Assert.True(rename.CanExecute(null));

        rename.Execute(null);
        Assert.True(hierarchy.FindRow(ids["A"])!.IsEditing);
        hierarchy.FindRow(ids["A"])!.CancelRename();

        duplicate.Execute(null);
        Assert.Equal(3, document.Children(ids["Root"]).Count);
        Assert.Equal(1, stack.UndoCount);

        delete.Execute(null);
        Assert.Equal(2, stack.UndoCount);
        Assert.Empty(selection.Selected);
        Assert.False(delete.CanExecute(null));
    }
}
