using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Tests.Undo.CommandInputs;

[CommandInput("SetFields")]
internal sealed class SetFieldsCommandInput : ICommandInput
{
    public CommandCase Create()
    {
        var schema = SampleScenes.LoadSchema();
        var (document, entity) = TestScenes.OneEntity();
        return new CommandCase(
            () => EditorStateDigest.Scene(document, schema),
            () => CommandCase.Execute(SetFieldsCommand.Create(document, entity, "Transform", ("localPosition", TestScenes.Vec3(1, 2, 3)))));
    }
}
