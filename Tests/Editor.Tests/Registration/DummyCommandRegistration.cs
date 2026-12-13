using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests.Registration;

// コマンドを足すのに、このファイル 1 つだけで足りる（ほかのファイルは、このダミーを知らない）。
[EditorCommand("DummyCommand")]
public sealed class DummyCommand : IUndoableCommand
{
    public string Name => "Dummy";

    public void Do()
    {
    }

    public void Undo()
    {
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
