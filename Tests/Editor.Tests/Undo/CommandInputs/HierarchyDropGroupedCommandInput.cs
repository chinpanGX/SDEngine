using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests.Undo.CommandInputs;

[CommandInput("Hierarchy.Drop")]
internal sealed class HierarchyDropGroupedCommandInput : ICommandInput
{
    public CommandCase Create()
    {
        var schema = SampleScenes.LoadSchema();
        var (document, ids) = SDEngine.Editor.Tests.TestScenes.Tree("Root(A,B)");
        var undo = new UndoStack();
        return new CommandCase(
            () => EditorStateDigest.Scene(document, schema),
            () => CommandCase.LastOf(undo, () => Assert.True(new HierarchyDrop(document, undo).Drop([ids["A"]], ids["B"], DropPosition.Inside))));
    }
}
