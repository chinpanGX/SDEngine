using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Tests.PrefabFiles;
using Xunit;

namespace SDEngine.Editor.Tests.Undo.CommandInputs;

[CommandInput("Prefab.Swap")]
internal sealed class PrefabSwapCommandInput : ICommandInput
{
    public CommandCase Create()
    {
        var context = PrefabTestContext.WithInstance("Box");
        var path = context.PathOfGuid(context.Instance("Box").SourcePrefab)!;
        // Prefab のファイルに書き戻す値を、インスタンスの上書きとして先に作る。
        context.Edit("Box", "Transform", "localPosition.0", 3f);
        return new CommandCase(
            () => EditorStateDigest.Combine(
                EditorStateDigest.Scene(context.Scene, PrefabTestContext.Schema),
                EditorStateDigest.Text("Prefab", context.Files.Read(path))),
            () => CommandCase.LastOf(context.Undo, () => Assert.True(context.ApplyRevert.ApplyProperty(context.Entity("Box").Id, "Transform", "localPosition"))),
            context);
    }
}
