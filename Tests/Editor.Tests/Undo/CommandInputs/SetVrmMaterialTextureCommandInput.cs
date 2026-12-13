using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector.Material;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Tests.Undo.CommandInputs;

[CommandInput("SetVrmMaterialTexture")]
internal sealed class SetVrmMaterialTextureCommandInput : ICommandInput
{
    public CommandCase Create()
    {
        var folder = Directory.CreateTempSubdirectory("vrmcmd").FullName;
        var document = new VrmMaterialOverrides(VrmMaterialOverridesTests.CreateVrm(folder));
        return new CommandCase(
            () => EditorStateDigest.VrmMaterialOverrides(document),
            () => CommandCase.Execute(new SetVrmMaterialTextureCommand(document, 0, "baseColorTexture", "Set Base", "fedcba9876543210fedcba9876543210")),
            new Cleanup(() => Directory.Delete(folder, true)));
    }
}
