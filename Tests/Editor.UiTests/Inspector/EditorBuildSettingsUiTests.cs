using FlaUI.Core.Definitions;
using SDEngine.Editor.Core.Assets;
using Xunit;

namespace SDEngine.Editor.UiTests;

// 書き出すシーンの一覧（.asset）を、製品のエディタが Inspector に出し、シーンの移動に合わせて書き直す。
public class EditorBuildSettingsUiTests
{
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(20);

    [DesktopFact]
    public void Selecting_the_asset_shows_the_scene_list()
    {
        using var folder = TempFolder.Create();
        var asset = Path.Combine(folder.Path, EditorBuildSettingsSerializer.FileName);
        File.Copy(Path.Combine(BuildOutput.RepositoryRoot, "Tests", "Data", "EditorBuildSettings", "known.asset"), asset);

        using var app = EditorApp.LaunchWithAsset(asset);

        Assert.NotNull(app.WaitForElementAnywhere("Inspector.EditorBuildSettings.Title", s_wait));
        Assert.NotNull(app.WaitForElementAnywhere("Inspector.EditorBuildSettings.Row.4.Enabled", s_wait));
        var disabled = app.FindElementAnywhere("Inspector.EditorBuildSettings.Row.1.Enabled");
        Assert.NotNull(disabled);
        Assert.Equal(ToggleState.Off, disabled.Patterns.Toggle.Pattern.ToggleState.Value);
        app.CloseNormally();
    }

    [DesktopFact]
    public void Moved_scene_is_rewritten_by_the_running_editor()
    {
        using var folder = TempFolder.Create();
        var project = Path.Combine(folder.Path, "project");
        Directory.CreateDirectory(Path.Combine(project, "Assets", "Scenes"));
        File.Copy(Path.Combine(BuildOutput.RepositoryRoot, "Tests", "Scenes", "inspector_basic.scene"), Path.Combine(project, "Assets", "Scenes", "A.scene"));
        var database = new AssetDatabase(project);
        database.Refresh();
        Assert.True(database.TryGetGuid("Assets/Scenes/A.scene", out var guid));
        var list = Path.Combine(project, EditorBuildSettingsSerializer.AssetPath);
        new EditorBuildSettingsDocument(list, [new(true, "Assets/Old/A.scene", guid)]).Save();

        using var app = EditorApp.LaunchProject(Path.Combine(folder.Path, "settings"), project, "--no-spawn");
        Assert.True(SpinWait.SpinUntil(() => HasRow(list, "Assets/Scenes/A.scene", guid), s_wait), "起動のときに path が直らない");

        Directory.Move(Path.Combine(project, "Assets", "Scenes"), Path.Combine(project, "Assets", "Levels"));
        Assert.True(SpinWait.SpinUntil(() => HasRow(list, "Assets/Levels/A.scene", guid), s_wait), "動かしたあとに path が直らない");
        app.CloseNormally();
    }

    // エディタが置き換えている途中は読めないことがあるので、次の回で読み直す。
    private static bool HasRow(string list, string path, AssetGuid guid)
    {
        try
        {
            return EditorBuildSettingsSerializer.ReadFile(list).Scenes.SequenceEqual([new(true, path, guid)]);
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException)
        {
            return false;
        }
    }
}
