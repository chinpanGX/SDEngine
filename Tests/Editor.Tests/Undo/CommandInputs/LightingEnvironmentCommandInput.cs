using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Lighting;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Tests.Undo.CommandInputs;

[CommandInput("Lighting.Environment")]
internal sealed class LightingEnvironmentCommandInput : ICommandInput
{
    public CommandCase Create()
    {
        var schema = SampleScenes.LoadSchema();
        var scene = new SceneDocument();
        var undo = new UndoStack();
        var model = new LightingViewModel(scene, undo);
        return new CommandCase(
            () => EditorStateDigest.Scene(scene, schema),
            () => CommandCase.LastOf(undo, () => model.SetEnvironmentIntensity(2.5f)),
            model);
    }
}
