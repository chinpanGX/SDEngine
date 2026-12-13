using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Tests.Undo.CommandInputs;

[CommandInput("Composite")]
internal sealed class CompositeCommandInput : ICommandInput
{
    public CommandCase Create()
    {
        var schema = SampleScenes.LoadSchema();
        var (document, entity) = TestScenes.OneEntity();
        return new CommandCase(
            () => EditorStateDigest.Scene(document, schema),
            () => CommandCase.Execute(new CompositeCommand("Move And Scale", [
                SetFieldsCommand.Create(document, entity, "Transform", ("localPosition", TestScenes.Vec3(1, 2, 3))),
                SetFieldsCommand.Create(document, entity, "Transform", ("localScale", TestScenes.Vec3(2, 2, 2))),
            ])));
    }
}
