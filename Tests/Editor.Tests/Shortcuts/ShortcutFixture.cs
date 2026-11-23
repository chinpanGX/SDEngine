using System.Windows.Input;
using SDEngine.Editor.Core.Shell;
using SDEngine.Editor.Core.Shortcuts;
using SDEngine.Editor.Tests.Fakes;

namespace SDEngine.Editor.Tests.Shortcuts;

/// <summary>呼ばれた回数を数える <see cref="ICommand"/>。実行したときに、決まった動作（<paramref name="onExecute"/>）もできる。</summary>
public sealed class CountingCommand(Action? onExecute = null) : ICommand
{
    public int ExecuteCount { get; private set; }

    public event EventHandler? CanExecuteChanged
    {
        add { }
        remove { }
    }

    public bool CanExecute(object? parameter) => true;

    public void Execute(object? parameter)
    {
        ExecuteCount++;
        onExecute?.Invoke();
    }
}

/// <summary>ショートカットの行き先（Undo、Redo、Save、Rename、Duplicate、Delete、FocusSelection）を、数えるだけの偽物にした <see cref="ShortcutMap"/>。</summary>
public sealed class ShortcutFixture
{
    private sealed class Shell(IReadOnlyDictionary<string, CountingCommand> commands, ICommand? undo) : UnavailableShellCommands
    {
        public override ICommand Undo => undo ?? commands["Undo"];

        public override ICommand Redo => commands["Redo"];

        public override ICommand Save => commands["Save"];

        public override ICommand Rename => commands["Rename"];

        public override ICommand Duplicate => commands["Duplicate"];

        public override ICommand Delete => commands["Delete"];
    }

    public ShortcutFixture(ICommand? focusSelection = null, ICommand? undo = null)
    {
        Channel = new FakeRuntimeChannel(connected: true);
        Tools = new ToolState(Channel);
        Commands = new Dictionary<string, CountingCommand>
        {
            ["Undo"] = new CountingCommand(),
            ["Redo"] = new CountingCommand(),
            ["Save"] = new CountingCommand(),
            ["Rename"] = new CountingCommand(),
            ["Duplicate"] = new CountingCommand(),
            ["Delete"] = new CountingCommand(),
            ["FocusSelection"] = new CountingCommand(),
        };
        Map = ShortcutMap.Create(Tools, new Shell(Commands, undo), focusSelection ?? Commands["FocusSelection"]);
    }

    public FakeRuntimeChannel Channel { get; }

    public ToolState Tools { get; }

    public Dictionary<string, CountingCommand> Commands { get; }

    public ShortcutMap Map { get; }
}
