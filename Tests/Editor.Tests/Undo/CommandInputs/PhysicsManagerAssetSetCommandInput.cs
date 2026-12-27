using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Tests.Undo.CommandInputs;

[CommandInput("PhysicsManagerAsset.Set")]
internal sealed class PhysicsManagerAssetSetCommandInput : ICommandInput
{
    public CommandCase Create()
    {
        var document = new PhysicsManagerAssetDocument();
        return new CommandCase(
            () => EditorStateDigest.PhysicsManagerAsset(document),
            () => CommandCase.Execute(PhysicsManagerAssetCommands.Set(document, "Matrix", settings => settings.WithLayerCollision(0, 4, false))));
    }
}
