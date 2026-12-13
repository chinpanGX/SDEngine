using SDEngine.Editor.Core.Registration;

namespace SDEngine.Editor.Core.Undo;

/// <summary>複数のコマンドを 1 回の Undo にする（複数選択の削除、複製など）。Undo は逆の順で戻す。</summary>
[EditorCommand("Composite")]
public sealed class CompositeCommand : IUndoableCommand
{
    private readonly IReadOnlyList<IUndoableCommand> _commands;

    public CompositeCommand(string name, IEnumerable<IUndoableCommand> commands)
    {
        Name = name;
        _commands = [.. commands];
    }

    public string Name { get; }

    /// <summary>途中で例外が出たときは、そこまでの分を逆の順で戻してから、例外をそのまま出す。</summary>
    public void Do()
    {
        var done = 0;
        try
        {
            foreach (var command in _commands)
            {
                command.Do();
                ++done;
            }
        }
        catch
        {
            for (var index = done - 1; index >= 0; --index)
            {
                _commands[index].Undo();
            }
            throw;
        }
    }

    public void Undo()
    {
        for (var index = _commands.Count - 1; index >= 0; --index)
        {
            _commands[index].Undo();
        }
    }
}
