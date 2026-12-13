using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Tests.Undo.CommandInputs;

[CommandInput("DeleteEntities")]
internal sealed class DeleteEntitiesCommandInput : ICommandInput
{
    public CommandCase Create()
    {
        var schema = SampleScenes.LoadSchema();
        var (document, ids) = SDEngine.Editor.Tests.TestScenes.Tree("Root(A,B)");
        return new CommandCase(
            () => EditorStateDigest.Scene(document, schema),
            () => CommandCase.Execute(DeleteEntitiesCommand.Create(document, [ids["A"]])));
    }
}
