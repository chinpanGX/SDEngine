using SDEngine.Editor.Core.Settings;
using Xunit;

namespace SDEngine.Editor.Tests.Settings;

// D-ENG-52、D-EDT-16: 設定のフォルダの既定と、--settings-dir での置き換え。
public class EditorSettingsPathsTests
{
    [Fact]
    public void SettingsDirArgumentOverridesTheDefault()
    {
        var paths = EditorSettingsPaths.FromArgs(["--settings-dir", @"C:\tmp\s"]);

        Assert.Equal(@"C:\tmp\s\Layout.xml", paths.LayoutFile);
        Assert.EndsWith(@"SDEngine\Editor\Layout.xml", EditorSettingsPaths.FromArgs([]).LayoutFile);
    }

    [Fact]
    public void DefaultFolderIsUnderLocalAppData()
    {
        var local = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);

        var paths = EditorSettingsPaths.FromArgs([]);

        Assert.Equal(Path.Combine(local, "SDEngine", "Editor"), paths.Directory);
    }

    [Fact]
    public void OtherArgumentsAreIgnored()
    {
        var paths = EditorSettingsPaths.FromArgs(["--test-scene", "a.scene", "--settings-dir", @"D:\x"]);

        Assert.Equal(@"D:\x", paths.Directory);
    }

    [Fact]
    public void SettingsDirWithoutAValueIsAnError()
    {
        Assert.Throws<ArgumentException>(() => EditorSettingsPaths.FromArgs(["--settings-dir"]));
    }

    [Theory]
    [InlineData("")]
    [InlineData(" \t")]
    [InlineData("--test-scene")]
    public void SettingsDirRequiresAFolderValue(string value)
    {
        Assert.Throws<ArgumentException>(() => EditorSettingsPaths.FromArgs(["--settings-dir", value]));
    }

    [Fact]
    public void NoActivateArgumentIsDetectedOnlyWhenPresent()
    {
        Assert.True(EditorLaunchOptions.HasNoActivate(["--settings-dir", @"D:\x", "--no-activate"]));
        Assert.False(EditorLaunchOptions.HasNoActivate(["--settings-dir", @"D:\x"]));
    }
}
