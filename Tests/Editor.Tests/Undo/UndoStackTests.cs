using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Undo;
using Xunit;
using static SDEngine.Editor.Tests.Undo.TestScenes;

namespace SDEngine.Editor.Tests.Undo;

// 受け入れ条件 1: コマンド単位の Undo / Redo の往復（FR-EDT-08）
public sealed class UndoStackTests
{
    [Fact]
    public void UndoAndRedoRestoreFieldValues()
    {
        var (document, cube) = OneEntity();
        var stack = new UndoStack();
        stack.Execute(SetFieldsCommand.Create(document, cube, "Transform", ("localPosition", Vec3(1, 2, 3))));
        Assert.Equal([1.0, 2, 3], Position(document, cube));
        stack.Undo();
        Assert.Equal([0.0, 0, 0], Position(document, cube));
        stack.Redo();
        Assert.Equal([1.0, 2, 3], Position(document, cube));
    }

    [Fact]
    public void NewCommandClearsRedo()
    {
        var stack = new UndoStack();
        stack.Execute(new CountingCommand());
        stack.Undo();
        Assert.True(stack.CanRedo);
        stack.Execute(new CountingCommand());
        Assert.False(stack.CanRedo);
    }

    [Fact]
    public void CanUndoAndCanRedoFollowTheHistoryAndRaiseChanged()
    {
        var stack = new UndoStack();
        var changed = 0;
        stack.Changed += (_, _) => ++changed;
        Assert.False(stack.CanUndo);
        Assert.False(stack.CanRedo);
        stack.Execute(new CountingCommand());
        Assert.True(stack.CanUndo);
        stack.Undo();
        Assert.False(stack.CanUndo);
        Assert.True(stack.CanRedo);
        stack.Redo();
        Assert.Equal(3, changed);
    }

    [Fact]
    public void UndoAndRedoOnAnEmptyHistoryDoNothing()
    {
        var stack = new UndoStack();
        stack.Undo();
        stack.Redo();
        Assert.Equal(0, stack.UndoCount);
        Assert.Equal(0, stack.RedoCount);
    }

    [Fact]
    public void ACommandThatFailsInDoIsNotPushed()
    {
        var (document, cube) = OneEntity();
        var stack = new UndoStack();
        var command = SetFieldsCommand.Create(document, cube, "Transform", ("noSuchField", Vec3(1, 2, 3)));
        Assert.Throws<KeyNotFoundException>(() => stack.Execute(command));
        Assert.False(stack.CanUndo);
    }

    [Fact]
    public void DragTransactionBecomesOneUndoEntry()
    {
        var (document, cube) = OneEntity();
        var stack = new UndoStack();
        using (var drag = stack.BeginTransaction("Move"))
        {
            for (var i = 1; i <= 10; ++i)
            {
                drag.Apply(SetFieldsCommand.Create(document, cube, "Transform", ("localPosition", Vec3(i, 0, 0))));
            }
            Assert.Equal(0, stack.UndoCount);
            Assert.Equal([10.0, 0, 0], Position(document, cube));
            drag.Commit();
        }
        Assert.Equal(1, stack.UndoCount);
        stack.Undo();
        Assert.Equal([0.0, 0, 0], Position(document, cube));
        stack.Redo();
        Assert.Equal([10.0, 0, 0], Position(document, cube));
    }

    [Fact]
    public void CancelledTransactionRestoresValuesAndAddsNothing()
    {
        var (document, cube) = OneEntity();
        var stack = new UndoStack();
        using (var drag = stack.BeginTransaction("Move"))
        {
            for (var i = 1; i <= 10; ++i)
            {
                drag.Apply(SetFieldsCommand.Create(document, cube, "Transform", ("localPosition", Vec3(i, 0, 0))));
            }
            drag.Cancel();
        }
        Assert.Equal(0, stack.UndoCount);
        Assert.Equal([0.0, 0, 0], Position(document, cube));
    }

    [Fact]
    public void DisposingAnUnfinishedTransactionCancelsIt()
    {
        var (document, cube) = OneEntity();
        var stack = new UndoStack();
        using (var drag = stack.BeginTransaction("Move"))
        {
            drag.Apply(SetFieldsCommand.Create(document, cube, "Transform", ("localPosition", Vec3(5, 0, 0))));
        }
        Assert.False(stack.IsTransactionOpen);
        Assert.Equal(0, stack.UndoCount);
        Assert.Equal([0.0, 0, 0], Position(document, cube));
    }

    [Fact]
    public void AnEmptyTransactionAddsNothing()
    {
        var stack = new UndoStack();
        using (var drag = stack.BeginTransaction("Move"))
        {
            drag.Commit();
        }
        Assert.Equal(0, stack.UndoCount);
        Assert.False(stack.IsTransactionOpen);
    }

    [Fact]
    public void CompositeCommandUndoesInReverseOrder()
    {
        var log = new List<string>();
        var stack = new UndoStack();
        stack.Execute(new CompositeCommand("Delete", [new RecordingCommand(log, "1"), new RecordingCommand(log, "2"), new RecordingCommand(log, "3")]));
        stack.Undo();
        Assert.Equal(["do 1", "do 2", "do 3", "undo 3", "undo 2", "undo 1"], log);
        Assert.Equal(1, stack.RedoCount);
        stack.Redo();
        Assert.Equal(["do 1", "do 2", "do 3"], log.Skip(6));
    }

    [Fact]
    public void UndoDuringAnOpenTransactionIsIgnored()
    {
        var (document, cube) = OneEntity();
        var stack = new UndoStack();
        stack.Execute(SetFieldsCommand.Create(document, cube, "Transform", ("localPosition", Vec3(1, 0, 0))));
        using var drag = stack.BeginTransaction("Move");
        drag.Apply(SetFieldsCommand.Create(document, cube, "Transform", ("localPosition", Vec3(2, 0, 0))));
        stack.Undo();
        stack.Redo();
        Assert.Equal([2.0, 0, 0], Position(document, cube));
        Assert.Equal(1, stack.UndoCount);
        Assert.Equal(0, stack.RedoCount);
    }

    [Fact]
    public void BeginningASecondTransactionThrows()
    {
        var stack = new UndoStack();
        using var first = stack.BeginTransaction("A");
        Assert.Throws<InvalidOperationException>(() => stack.BeginTransaction("B"));
    }

    [Fact]
    public void RecordedValuesAreCopiesNotReferences()
    {
        var (document, cube) = OneEntity();
        var stack = new UndoStack();
        var value = new JsonArray(1.0, 2.0, 3.0);
        stack.Execute(SetFieldsCommand.Create(document, cube, "Transform", ("localPosition", value)));
        value[0] = 99.0;
        stack.Undo();
        stack.Redo();
        Assert.Equal([1.0, 2, 3], Position(document, cube));
    }

    [Fact]
    public void NestedFieldPathsRoundTrip()
    {
        var (document, cube) = OneEntity();
        var stack = new UndoStack();
        stack.Execute(SetFieldsCommand.Create(document, cube, "Transform", ("localPosition.1", JsonValue.Create(7.0))));
        Assert.Equal([0.0, 7, 0], Position(document, cube));
        stack.Undo();
        Assert.Equal([0.0, 0, 0], Position(document, cube));
    }
}
