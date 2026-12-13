using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector.Material;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Tests.Undo.CommandInputs;

[CommandInput("SetVrmMaterialValue")]
internal sealed class SetVrmMaterialValueCommandInput : ICommandInput
{
    public CommandCase Create()
    {
        var folder = Directory.CreateTempSubdirectory("vrmcmd").FullName;
        var document = new VrmMaterialOverrides(VrmMaterialOverridesTests.CreateVrm(folder));
        return new CommandCase(
            () => EditorStateDigest.VrmMaterialOverrides(document),
            () => CommandCase.Execute(new SetVrmMaterialValueCommand(document, 0, "alphaCutoff", "Set Cutoff", [0.8f])),
            new Cleanup(() => Directory.Delete(folder, true)));
    }
}
