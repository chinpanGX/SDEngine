using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Tests.PrefabFiles;
using Xunit;

namespace SDEngine.Editor.Tests.Undo.CommandInputs;

[CommandInput("Prefab.Unlink")]
internal sealed class PrefabUnlinkCommandInput : ICommandInput
{
    public CommandCase Create()
    {
        var context = PrefabTestContext.WithInstance("Box");
        return new CommandCase(
            () => EditorStateDigest.Scene(context.Scene, PrefabTestContext.Schema),
            () => CommandCase.LastOf(context.Undo, () => Assert.True(context.Unpacker.Unpack(context.Entity("Box")))),
            context);
    }
}
