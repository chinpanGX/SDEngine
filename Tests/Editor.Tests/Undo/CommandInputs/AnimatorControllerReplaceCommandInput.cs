using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Tests.Undo.CommandInputs;

[CommandInput("AnimatorController.Replace")]
internal sealed class AnimatorControllerReplaceCommandInput : ICommandInput
{
    public CommandCase Create()
    {
        var document = AnimatorControllerSamples.Full();
        var loaded = AnimatorControllerSamples.Full();
        AnimatorControllerCommands.Set(loaded, "Remove State", data => AnimatorControllerEdit.RemoveState(data, 102)).Do();
        return new CommandCase(
            () => EditorStateDigest.AnimatorController(document),
            () => CommandCase.Execute(AnimatorControllerCommands.Replace(
                document, AnimatorControllerSerializer.Read(AnimatorControllerSerializer.Write(loaded)))));
    }
}
