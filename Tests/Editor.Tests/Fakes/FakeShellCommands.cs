using System.Windows.Input;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Shell;

namespace SDEngine.Editor.Tests.Fakes;

/// <summary>メニューの行き先の偽物。呼ばれたコマンドの名前を <see cref="Calls"/> に順に足す。</summary>
public sealed class FakeShellCommands : IShellCommands
{
    public FakeShellCommands()
    {
        Save = Make("Save");
        Exit = Make("Exit");
        Undo = Make("Undo");
        Redo = Make("Redo");
        Duplicate = Make("Duplicate");
        Delete = Make("Delete");
        Rename = Make("Rename");
        OpenRenderingDebugger = Make("OpenRenderingDebugger");
        About = Make("About");
    }

    public List<string> Calls { get; } = [];

    /// <summary>メニューの順に、つながるはずのコマンド。</summary>
    public IReadOnlyList<string> ExpectedCalls { get; } =
        ["Save", "Exit", "Undo", "Redo", "Duplicate", "Delete", "Rename", "OpenRenderingDebugger", "About"];

    public ICommand Save { get; }

    public ICommand Exit { get; }

    public ICommand Undo { get; }

    public ICommand Redo { get; }

    public ICommand Duplicate { get; }

    public ICommand Delete { get; }

    public ICommand Rename { get; }

    public ICommand OpenRenderingDebugger { get; }

    public ICommand About { get; }

    private RelayCommand Make(string name)
    {
        return new RelayCommand(() => Calls.Add(name));
    }
}
