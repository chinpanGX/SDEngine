using SDEngine.Editor.Core.Shell;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Shell;

// 受け入れ条件 1（FR-EDT-05）
public sealed class MainMenuViewModelTests
{
    [Fact]
    public void TopLevelMenusAreTheSevenOfS01()
    {
        var menu = MainMenuViewModel.Create(new FakeShellCommands());
        Assert.Equal(["File", "Edit", "Assets", "GameObject", "Component", "Window", "Help"],
                     menu.Items.Select(item => item.Header));
    }

    [Fact]
    public void EveryLeafMenuItemHasACommandThatReachesItsService()
    {
        var commands = new FakeShellCommands();
        foreach (var leaf in MainMenuViewModel.Create(commands).Leaves())
        {
            Assert.NotNull(leaf.Command);
            leaf.Command.Execute(null);
        }
        Assert.Equal(commands.ExpectedCalls, commands.Calls);
    }

    [Fact]
    public void SaveShowsCtrlS()
    {
        var save = MainMenuViewModel.Create(new FakeShellCommands()).Leaves().Single(leaf => leaf.Header == "Save");
        Assert.Equal("Ctrl+S", save.InputGestureText);
    }

    [Fact]
    public void UnavailableShellCommandsCannotExecute()
    {
        foreach (var leaf in MainMenuViewModel.Create(new UnavailableShellCommands()).Leaves())
        {
            Assert.False(leaf.Command!.CanExecute(null), leaf.Header);
        }
    }
}
