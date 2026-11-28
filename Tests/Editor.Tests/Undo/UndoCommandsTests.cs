using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests.Undo;

public sealed class UndoCommandsTests
{
    [Fact]
    public void UndoCommandCommitsPendingInputBeforeUndoing()
    {
        var log = new List<string>();
        var stack = new UndoStack();
        stack.Execute(new RecordingCommand(log, "edit"));
        var commands = new UndoCommands(stack, new FakeCommitter(() => log.Add("commit")));
        commands.UndoCommand.Execute(null);
        Assert.Equal(["do edit", "commit", "undo edit"], log);
    }

    [Fact]
    public void RedoCommandCommitsPendingInputBeforeRedoing()
    {
        var log = new List<string>();
        var stack = new UndoStack();
        stack.Execute(new RecordingCommand(log, "edit"));
        stack.Undo();
        var commands = new UndoCommands(stack, new FakeCommitter(() => log.Add("commit")));
        commands.RedoCommand.Execute(null);
        Assert.Equal(["do edit", "undo edit", "commit", "do edit"], log);
    }

    [Fact]
    public void CommandsCanExecuteFollowsTheHistory()
    {
        var stack = new UndoStack();
        var commands = new UndoCommands(stack, new FakeCommitter(() => { }));
        Assert.False(commands.UndoCommand.CanExecute(null));
        Assert.False(commands.RedoCommand.CanExecute(null));
        stack.Execute(new CountingCommand());
        Assert.True(commands.UndoCommand.CanExecute(null));
        stack.Undo();
        Assert.True(commands.RedoCommand.CanExecute(null));
    }

    [Fact]
    public void CommittingPendingInputCanPushANewCommandBeforeUndo()
    {
        // 入力中の文字の確定が 1 つのコマンドになるとき、Undo はその確定を戻す（確定してから Undo。Scene View の入力と同じ順）。
        var log = new List<string>();
        var stack = new UndoStack();
        var commands = new UndoCommands(stack, new FakeCommitter(() => stack.Execute(new RecordingCommand(log, "text"))));
        commands.UndoCommand.Execute(null);
        Assert.Equal(["do text", "undo text"], log);
    }
}
