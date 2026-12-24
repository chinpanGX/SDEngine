using SDEngine.Editor.Core.Hub;
using Xunit;

namespace SDEngine.Editor.Tests.Hub;

/// <summary>Hub.exe の引数から、一覧のファイルと、Editor.exe に渡す引数を決める。</summary>
public sealed class HubOptionsTests
{
    [Fact]
    public void FromArgs_WithoutArguments_UsesTheHubFolder()
    {
        var options = HubOptions.FromArgs([]);

        var localAppData = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
        Assert.Equal(Path.Combine(localAppData, "SDEngine", "Hub", "Projects.json"), options.ProjectsFile);
        Assert.Empty(options.EditorArguments);
        Assert.False(options.NoActivate);
    }

    [Fact]
    public void FromArgs_PassesTheAbsoluteSettingsFolder()
    {
        var options = HubOptions.FromArgs(["--settings-dir", "rel", "--no-activate"]);

        var folder = Path.Combine(Directory.GetCurrentDirectory(), "rel");
        Assert.Equal(Path.Combine(folder, "Projects.json"), options.ProjectsFile);
        Assert.Equal(["--settings-dir", folder, "--no-activate"], options.EditorArguments);
        Assert.True(options.NoActivate);
    }

    [Theory]
    [InlineData("--settings-dir")]
    [InlineData("--settings-dir", "--no-activate")]
    public void FromArgs_WithoutTheValue_Throws(params string[] args)
    {
        Assert.Throws<ArgumentException>(() => HubOptions.FromArgs(args));
    }
}
