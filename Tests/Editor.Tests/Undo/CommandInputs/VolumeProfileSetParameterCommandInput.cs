using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Sync;
using System.Text.Json.Nodes;

namespace SDEngine.Editor.Tests.Undo.CommandInputs;

[CommandInput("VolumeProfile.SetParameter")]
internal sealed class VolumeProfileSetParameterCommandInput : ICommandInput
{
    public CommandCase Create()
    {
        var document = VolumeProfileSerializer.Read(VolumeSamples.SampleText, VolumeSamples.LoadSchema());
        return new CommandCase(
            () => EditorStateDigest.Profile(document),
            () => CommandCase.Execute(VolumeProfileCommands.SetValue(document, VolumeSamples.All, "clampedValue", JsonValue.Create(1.5))));
    }
}
