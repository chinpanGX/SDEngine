using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Tests.Undo.CommandInputs;

[CommandInput("AddComponent")]
internal sealed class AddComponentCommandInput : ICommandInput
{
    public CommandCase Create()
    {
        var schema = SampleScenes.LoadSchema();
        var (document, entity) = TestScenes.OneEntity();
        return new CommandCase(
            () => EditorStateDigest.Scene(document, schema),
            () => CommandCase.Execute(new AddComponentCommand(document, entity, schema, "Camera")));
    }
}
