using SDEngine.Editor.Core.Assets;
using Xunit;

namespace SDEngine.Editor.Tests.Cli;

// projectsettings のグループ。
public sealed class CliProjectSettingsTests : IDisposable
{
    private const string DefaultPath = "Assets/Settings/ProjectSettings.asset";

    private readonly CliTestHost _host = new();

    private string Folder => Path.GetFileName(_host.Root);

    public void Dispose() => _host.Dispose();

    private static string Json(string company, string product, string version) =>
        $$"""{"companyName":"{{company}}","productName":"{{product}}","bundleVersion":"{{version}}"}""" + "\n";

    private string Run(params string[] args)
    {
        var result = _host.Run(["projectsettings", .. args]);
        Assert.True(result.ExitCode == 0, result.Error);
        return result.Output;
    }

    [Fact]
    public void Create_List_Set()
    {
        Assert.Equal(1, _host.Run("projectsettings", "list").ExitCode);
        Assert.Equal(1, _host.Run("projectsettings", "set", "companyName", "A").ExitCode);
        Assert.False(File.Exists(_host.PathOf(DefaultPath)));

        Assert.Contains(DefaultPath, Run("create", "Assets/Settings"));
        Assert.True(File.Exists(_host.PathOf(DefaultPath + ".meta")));
        Assert.Equal(Json("DefaultCompany", Folder, "0.1.0"), Run("list"));

        Assert.Equal(Json("会社", Folder, "0.1.0"), Run("set", "companyName", "会社"));
        Run("set", DefaultPath, "productName", "ゲーム");
        Run("set", "bundleVersion", "1.2.3");
        Run("create", "Assets/Settings");
        Assert.Equal(Json("会社", "ゲーム", "1.2.3"), Run("list"));

        Run("set", "productName", "");
        Assert.Equal(Json("会社", Folder, "1.2.3"), Run("list", DefaultPath));
        Assert.Equal(Folder, ProjectSettingsSerializer.ReadFile(_host.PathOf(DefaultPath)).Settings.ProductName);
        Run("set", "companyName", "");
        Run("set", "bundleVersion", "");
        Assert.Equal(Json("DefaultCompany", Folder, "0.1.0"), Run("list"));
    }

    [Fact]
    public void Set_WithOut_KeepsTheSource()
    {
        Run("create", "Assets/Settings");
        var before = File.ReadAllBytes(_host.PathOf(DefaultPath));

        Assert.Equal(Json("会社", Folder, "0.1.0"), Run("set", "companyName", "会社", "--out", "Assets/Other/copy.asset"));

        Assert.Equal(before, File.ReadAllBytes(_host.PathOf(DefaultPath)));
        Assert.Equal(Json("会社", Folder, "0.1.0"), Run("list", "Assets/Other/copy.asset"));
    }

    [Fact]
    public void InvalidInput_FailsWithoutWriting()
    {
        Run("create", "Assets/Settings");
        var before = File.ReadAllBytes(_host.PathOf(DefaultPath));

        var result = _host.Run("projectsettings", "set", "version", "1.2.3");

        Assert.Equal(1, result.ExitCode);
        Assert.Contains("version", result.Error);
        Assert.Equal(before, File.ReadAllBytes(_host.PathOf(DefaultPath)));

        const string Broken = "--- !u!129 &1\nOther:\n  a: 1\n";
        File.WriteAllText(_host.PathOf(DefaultPath), Broken);
        Assert.Equal(1, _host.Run("projectsettings", "list").ExitCode);
        Assert.Equal(1, _host.Run("projectsettings", "set", "companyName", "A").ExitCode);
        Assert.Equal(Broken, File.ReadAllText(_host.PathOf(DefaultPath)));
    }
}
