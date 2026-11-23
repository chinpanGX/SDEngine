using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using Xunit;
using static SDEngine.Editor.Tests.Undo.TestScenes;

namespace SDEngine.Editor.Tests.Undo;

// FR-EDT-08: Do も Undo も Redo も、SceneDocument.Changed → EditCommandBuilder の同じ道筋でランタイムへ送る
public sealed class UndoSendingTests
{
    private static double[] SentPosition(FakeRuntimeChannel channel)
    {
        return [.. channel.LastSent<SetFields>().Fields!["localPosition"]!.AsArray().Select(node => node!.GetValue<double>())];
    }

    [Fact]
    public void UndoSendsTheRestoredValueAndRedoSendsTheNewOne()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var (document, cube) = OneEntity();
        using var builder = new EditCommandBuilder(document, channel);
        var stack = new UndoStack();
        stack.Execute(SetFieldsCommand.Create(document, cube, "Transform", ("localPosition", Vec3(1, 0, 0))));
        stack.Undo();
        Assert.Equal(2, channel.Sent<SetFields>().Count);
        Assert.Equal([0.0, 0, 0], SentPosition(channel));
        stack.Redo();
        Assert.Equal([1.0, 0, 0], SentPosition(channel));
    }

    [Fact]
    public void UndoWorksWhileTheRuntimeIsStopped()
    {
        var channel = new FakeRuntimeChannel(connected: false);
        var (document, cube) = OneEntity();
        using var builder = new EditCommandBuilder(document, channel);
        var stack = new UndoStack();
        stack.Execute(SetFieldsCommand.Create(document, cube, "Transform", ("localPosition", Vec3(1, 0, 0))));
        stack.Undo();
        Assert.Equal([0.0, 0, 0], Position(document, cube));
        Assert.Empty(channel.SentEnvelopes);
    }
}
