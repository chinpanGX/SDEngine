using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Tests.Undo.CommandInputs;

[CommandInput("InputManagerAsset.SetAxes")]
internal sealed class InputManagerAssetSetAxesCommandInput : ICommandInput
{
    public CommandCase Create()
    {
        var document = new InputManagerAssetDocument();
        return new CommandCase(
            () => EditorStateDigest.InputManagerAsset(document),
            () => CommandCase.Execute(InputManagerAssetCommands.SetAxis(document, 0, "Sensitivity", axis => axis with { Sensitivity = axis.Sensitivity + 1 })));
    }
}
