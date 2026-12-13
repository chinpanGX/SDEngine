using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Tests.Undo.CommandInputs;

[CommandInput("VolumeProfile.ReplaceContent")]
internal sealed class VolumeProfileReplaceContentCommandInput : ICommandInput
{
    public CommandCase Create()
    {
        var document = VolumeProfileSerializer.Read(VolumeSamples.SampleText, VolumeSamples.LoadSchema());
        return new CommandCase(
            () => EditorStateDigest.Profile(document),
            () => CommandCase.Execute(VolumeProfileCommands.ReplaceContent(document, new VolumeProfileDocument(document.Schema))));
    }
}
