using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Tests.Undo.CommandInputs;

[CommandInput("EditorBuildSettings.SetScenes")]
internal sealed class EditorBuildSettingsSetScenesCommandInput : ICommandInput
{
    public CommandCase Create()
    {
        var document = new EditorBuildSettingsDocument();
        return new CommandCase(
            () => EditorStateDigest.EditorBuildSettings(document),
            () => CommandCase.Execute(EditorBuildSettingsCommands.Add(document, "Assets/A.scene", AssetGuid.Parse("a1000000000000000000000000000001"))));
    }
}
