using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Sync;

namespace SDEngine.Editor.Tests.Undo.CommandInputs;

[CommandInput("ProjectSettings.Set")]
internal sealed class ProjectSettingsSetCommandInput : ICommandInput
{
    public CommandCase Create()
    {
        var document = new ProjectSettingsDocument();
        return new CommandCase(
            () => EditorStateDigest.ProjectSettings(document),
            () => CommandCase.Execute(ProjectSettingsCommands.Set(document, "Change Version", settings => settings with { Version = "2.0.0" })));
    }
}
