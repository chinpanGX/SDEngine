using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Tests.Undo.CommandInputs;

[CommandInput("CreateEntity")]
internal sealed class CreateEntityCommandInput : ICommandInput
{
    public CommandCase Create()
    {
        var schema = SampleScenes.LoadSchema();
        var (document, entity) = TestScenes.OneEntity();
        return new CommandCase(
            () => EditorStateDigest.Scene(document, schema),
            () => CommandCase.Execute(new CreateEntityCommand(document, EntityId.NewId(), null, "Thing", EntityTemplates.Get("Cube").Build(schema))));
    }
}
