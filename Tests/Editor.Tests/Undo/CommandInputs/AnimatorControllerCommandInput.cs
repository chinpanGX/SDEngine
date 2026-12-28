using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Tests.Undo.CommandInputs;

[CommandInput("AnimatorController.Set")]
internal sealed class AnimatorControllerCommandInput : ICommandInput
{
    public CommandCase Create()
    {
        var document = AnimatorControllerSamples.Full();
        return new CommandCase(
            () => EditorStateDigest.AnimatorController(document),
            () => CommandCase.Execute(AnimatorControllerCommands.Set(document, "Remove State", data => AnimatorControllerEdit.RemoveState(data, 102))));
    }
}
