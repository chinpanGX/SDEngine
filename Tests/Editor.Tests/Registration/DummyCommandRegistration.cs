using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Undo.CommandInputs;
using Xunit;

namespace SDEngine.Editor.Tests.Registration;

// コマンドを足すのに、このファイル 1 つだけで足りる（ほかのファイルは、このダミーを知らない）。
[EditorCommand("DummyCommand")]
public sealed class DummyCommand : IUndoableCommand
{
    public string Name => "Dummy";

    /// <summary>Do の回数から Undo の回数を引いたもの。実行→Undo→Redo の共通のテストが、状態として見る。</summary>
    public int DoneCount { get; private set; }

    public void Do()
    {
        DoneCount++;
    }

    public void Undo()
    {
        DoneCount--;
    }
}

[CommandInput("DummyCommand")]
internal sealed class DummyCommandInput : ICommandInput
{
    public CommandCase Create()
    {
        var command = new DummyCommand();
        return new CommandCase(() => (ulong)command.DoneCount, () => CommandCase.Execute(command));
    }
}

public sealed class DummyCommandRegistrationTests
{
    [Fact]
    public void CommandAddedInOneNewFileAppearsInTheRegistry()
    {
        var registry = EditorRegistry.Scan([typeof(DummyCommand).Assembly]);
        Assert.Contains(registry.Commands, command => command.Id == "DummyCommand" && command.CommandType == typeof(DummyCommand));
    }
}
