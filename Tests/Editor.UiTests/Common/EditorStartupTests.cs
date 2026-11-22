using Xunit;

namespace SDEngine.Editor.UiTests;

public class EditorStartupTests
{
    [DesktopFact]
    public void InvalidSettingsDirEndsStartupBeforeSaving()
    {
        using var settings = TempFolder.Create();
        string[][] invalidArguments = [["--settings-dir"], ["--settings-dir", ""], ["--settings-dir", " \t"]];
        foreach (var arguments in invalidArguments)
        {
            Assert.Equal(2, EditorApp.RunUntilExit(settings.Path, arguments));
            Assert.Empty(Directory.EnumerateFileSystemEntries(settings.Path));
        }
    }
}
