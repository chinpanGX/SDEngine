using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Tests.PrefabFiles;
using Xunit;

namespace SDEngine.Editor.Tests.Undo.CommandInputs;

[CommandInput("Prefab.Link")]
internal sealed class PrefabLinkCommandInput : ICommandInput
{
    public CommandCase Create()
    {
        var context = PrefabTestContext.WithEntity("Box");
        return new CommandCase(
            () => EditorStateDigest.Scene(context.Scene, PrefabTestContext.Schema),
            () => CommandCase.LastOf(context.Undo, () => Assert.NotNull(context.Creator.CreateFromEntity(context.Entity("Box"), "Assets"))),
            context);
    }
}
