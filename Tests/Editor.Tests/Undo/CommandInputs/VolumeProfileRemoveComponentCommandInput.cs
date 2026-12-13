using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Tests.Undo.CommandInputs;

[CommandInput("VolumeProfile.RemoveComponent")]
internal sealed class VolumeProfileRemoveComponentCommandInput : ICommandInput
{
    public CommandCase Create()
    {
        var document = VolumeProfileSerializer.Read(VolumeSamples.SampleText, VolumeSamples.LoadSchema());
        return new CommandCase(
            () => EditorStateDigest.Profile(document),
            () => CommandCase.Execute(VolumeProfileCommands.RemoveComponent(document, VolumeSamples.Second)));
    }
}
