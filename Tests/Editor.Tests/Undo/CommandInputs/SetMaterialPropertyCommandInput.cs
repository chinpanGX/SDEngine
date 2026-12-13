using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Commands;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Tests.Undo.CommandInputs;

[CommandInput("SetMaterialProperty")]
internal sealed class SetMaterialPropertyCommandInput : ICommandInput
{
    public CommandCase Create()
    {
        var material = MaterialDocument.CreateLit("Floor_Lit");
        return new CommandCase(
            () => EditorStateDigest.Material(material),
            () => CommandCase.Execute(new SetMaterialPropertyCommand(material, new FloatChange("_Smoothness", 0.8f))));
    }
}
