using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Tests.Undo.CommandInputs;

[CommandInput("VolumeProfile.AddComponent")]
internal sealed class VolumeProfileAddComponentCommandInput : ICommandInput
{
    public CommandCase Create()
    {
        var document = new VolumeProfileDocument(VolumeSamples.LoadSchema());
        return new CommandCase(
            () => EditorStateDigest.Profile(document),
            () => CommandCase.Execute(VolumeProfileCommands.AddComponent(document, VolumeSamples.All)));
    }
}
