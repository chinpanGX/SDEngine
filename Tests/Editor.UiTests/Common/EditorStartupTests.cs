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

    [DesktopFact]
    public void ProjectWithoutAssetsEndsStartupWithReason()
    {
        using var settings = TempFolder.Create();
        using var project = TempFolder.Create();

        var (exitCode, error) = EditorApp.RunUntilExit(
            EditorApp.EditorExePath(), settings.Path, ["--settings-dir", settings.Path, "--project", project.Path]);

        Assert.Equal(2, exitCode);
        Assert.Contains(project.Path, error);
    }

    [DesktopFact]
    public void PackageWithoutHubEndsStartupWithReason()
    {
        using var settings = TempFolder.Create();
        using var package = TempFolder.Create();
        var source = Path.GetDirectoryName(EditorApp.EditorExePath())!;
        string[] files = [.. Directory.GetFiles(source, "*.dll"), .. new[] { "Editor.exe", "Editor.runtimeconfig.json", "Editor.deps.json" }.Select(BuildOutput.BinFile)];
        foreach (var file in files)
        {
            File.Copy(file, Path.Combine(package.Path, Path.GetFileName(file)));
        }
        // 一式かどうかは、この 2 つがあるかで決まる。
        Directory.CreateDirectory(Path.Combine(package.Path, "include"));
        File.WriteAllText(Path.Combine(package.Path, "SDEngine.lib"), "");

        var (exitCode, error) = EditorApp.RunUntilExit(
            Path.Combine(package.Path, "Editor.exe"), package.Path, ["--settings-dir", settings.Path]);

        Assert.Equal(5, exitCode);
        Assert.Contains(Path.Combine(package.Path, "Hub.exe"), error);
    }
}
