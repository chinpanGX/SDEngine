using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Tests.Undo.CommandInputs;

[CommandInput("RenderPipelineAsset.SetValues")]
internal sealed class RenderPipelineAssetSetValuesCommandInput : ICommandInput
{
    public CommandCase Create()
    {
        var document = new RenderPipelineAssetDocument();
        return new CommandCase(
            () => EditorStateDigest.RenderPipelineAsset(document),
            () => CommandCase.Execute(RenderPipelineAssetCommands.Set(document, "HDR", values => values with { Hdr = !values.Hdr })));
    }
}
