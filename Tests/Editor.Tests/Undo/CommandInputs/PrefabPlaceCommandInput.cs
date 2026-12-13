using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Tests.PrefabFiles;
using Xunit;

namespace SDEngine.Editor.Tests.Undo.CommandInputs;

[CommandInput("Prefab.Place")]
internal sealed class PrefabPlaceCommandInput : ICommandInput
{
    public CommandCase Create()
    {
        var context = PrefabTestContext.WithInstance("Box");
        var guid = context.Instance("Box").SourcePrefab;
        return new CommandCase(
            () => EditorStateDigest.Scene(context.Scene, PrefabTestContext.Schema),
            () => CommandCase.LastOf(context.Undo, () => context.Place(guid, null)),
            context);
    }
}
