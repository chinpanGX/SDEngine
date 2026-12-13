using SDEngine.Editor.Core.Inspector.Volume;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Tests.Undo.CommandInputs;

[CommandInput("Volume.AssignNewProfile")]
internal sealed class AssignNewProfileCommandInput : ICommandInput
{
    private const string NewPath = "Assets/Profiles/Made.volumeprofile";

    public CommandCase Create()
    {
        var rig = new VolumeFixtures.Rig(VolumeFixtures.ProfilePath);
        // 作った Profile が置き場にあるかも状態に含める（Undo で置き場から外れること）。
        return new CommandCase(
            () => EditorStateDigest.Combine(
                EditorStateDigest.Scene(rig.Scene, rig.Schema),
                rig.Store.FindOpen(NewPath) is { } made ? EditorStateDigest.Profile(made) : 0),
            () => CommandCase.Execute(VolumeInspectorCommands.AssignNewProfile(rig.Context, rig.Store, NewPath, null)),
            rig);
    }
}
