using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Tests.Undo.CommandInputs;

[CommandInput("PhysicsMaterial.Set")]
internal sealed class PhysicsMaterialCommandInput : ICommandInput
{
    public CommandCase Create()
    {
        var document = new PhysicsMaterialDocument();
        return new CommandCase(
            () => EditorStateDigest.PhysicsMaterial(document),
            () => CommandCase.Execute(PhysicsMaterialCommands.Set(document, "Change Bounciness", data => data with { Bounciness = 0.5f })));
    }
}
