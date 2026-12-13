using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Tests.Undo.CommandInputs;

[CommandInput("RemoveComponent")]
internal sealed class RemoveComponentCommandInput : ICommandInput
{
    public CommandCase Create()
    {
        var schema = SampleScenes.LoadSchema();
        var (document, entity) = TestScenes.OneEntity();
        new AddComponentCommand(document, entity, schema, "Camera").Do();
        return new CommandCase(
            () => EditorStateDigest.Scene(document, schema),
            () => CommandCase.Execute(new RemoveComponentCommand(document, entity, "Camera")));
    }
}
