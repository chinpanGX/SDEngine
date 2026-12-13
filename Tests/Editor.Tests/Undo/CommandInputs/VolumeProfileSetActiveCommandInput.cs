using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Tests.Undo.CommandInputs;

[CommandInput("VolumeProfile.SetActive")]
internal sealed class VolumeProfileSetActiveCommandInput : ICommandInput
{
    public CommandCase Create()
    {
        var document = VolumeProfileSerializer.Read(VolumeSamples.SampleText, VolumeSamples.LoadSchema());
        return new CommandCase(
            () => EditorStateDigest.Profile(document),
            () => CommandCase.Execute(VolumeProfileCommands.SetActive(document, VolumeSamples.Second, true)));
    }
}
