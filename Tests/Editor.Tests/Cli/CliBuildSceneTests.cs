using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using Xunit;

namespace SDEngine.Editor.Tests.Cli;

// buildscene のグループと、asset の名前の変更に伴う一覧の書き直し。
[Collection(RenderLauncherCollection.Name)]
public sealed class CliBuildSceneTests : IDisposable
{
    private const string ListPath = EditorBuildSettingsSerializer.AssetPath;

    private readonly CliTestHost _host = new();

    public CliBuildSceneTests()
    {
        foreach (var name in new[] { "A.scene", "B.scene", "C.scene", "M.mat" })
        {
            Write("Assets/" + name, "x");
        }
    }

    public void Dispose()
    {
        if (File.Exists(_host.PathOf(ListPath)))
        {
            File.SetAttributes(_host.PathOf(ListPath), FileAttributes.Normal);
        }
        _host.Dispose();
    }

    private void Write(string relative, string text)
    {
        var path = _host.PathOf(relative);
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        File.WriteAllText(path, text);
    }

    private JsonArray Run(params string[] args)
    {
        var result = _host.Run(["buildscene", .. args]);
        Assert.True(result.ExitCode == 0, result.Error);
        return JsonNode.Parse(result.Output)!["scenes"]!.AsArray();
    }

    // ファイルの行の名前。オフの行には - を付ける。
    private string Names() => string.Concat(EditorBuildSettingsSerializer.ReadFile(_host.PathOf(ListPath)).Scenes
        .Select(scene => Path.GetFileNameWithoutExtension(scene.Path) + (scene.Enabled ? "" : "-")));

    [Fact]
    public void VerbsRewriteTheFile()
    {
        Run("add", "Assets/A.scene");
        Assert.Equal("A", Names());
        Assert.True(File.Exists(_host.PathOf(ListPath + ".meta")));
        Run("add", "Assets/B.scene");
        Assert.Equal("AB", Names());
        Run("add", "Assets/C.scene");
        Assert.Equal("ABC", Names());
        Run("move", "2", "0");
        Assert.Equal("CAB", Names());
        Run("enable", "1", "false");
        Assert.Equal("CA-B", Names());
        Run("remove", "2");
        Assert.Equal("CA-", Names());

        var rows = Run("list");
        Assert.Equal([0, null], rows.Select(row => (int?)row!["buildIndex"]));
        Assert.Equal([0, 1], rows.Select(row => (int)row!["row"]!));
        Assert.Equal([true, false], rows.Select(row => (bool)row!["enabled"]!));
        Assert.Equal(["Assets/C.scene", "Assets/A.scene"], rows.Select(row => (string)row!["path"]!));
        Assert.All(rows, row => Assert.False((bool)row!["missing"]!));
        Assert.True(AssetGuid.TryParse((string)rows[0]!["guid"]!, out _));
    }

    [Fact]
    public void ListCountsARowWithoutAPath()
    {
        Write(ListPath,
            "%YAML 1.1\n--- !u!1045 &1\nEditorBuildSettings:\n  m_Scenes:\n"
            + "  - enabled: 1\n    path: Assets/X.scene\n    guid: a1000000000000000000000000000001\n"
            + "  - enabled: 1\n    guid: a1000000000000000000000000000002\n"
            + "  - enabled: 1\n    path: Assets/Y.scene\n    guid: a1000000000000000000000000000003\n");

        var rows = Run("list");

        Assert.Equal([0, 1, 2], rows.Select(row => (int)row!["buildIndex"]!));
        Assert.Equal(string.Empty, (string)rows[1]!["path"]!);
        Assert.True((bool)rows[1]!["missing"]!);
    }

    [Theory]
    [InlineData("add", "Assets/None.scene")]
    [InlineData("add", "Assets/M.mat")]
    [InlineData("remove", "9")]
    [InlineData("move", "0", "9")]
    [InlineData("enable", "0", "yes")]
    public void FailuresKeepTheFile(params string[] args)
    {
        Run("add", "Assets/A.scene");
        var before = CliTestHost.Hash(_host.PathOf(ListPath));

        var result = _host.Run(["buildscene", .. args]);

        Assert.Equal(1, result.ExitCode);
        Assert.NotEmpty(result.Error);
        Assert.Equal(before, CliTestHost.Hash(_host.PathOf(ListPath)));
    }

    [Fact]
    public void FailuresWithoutTheAssetDoNotCreateIt()
    {
        Assert.Equal(1, _host.Run("buildscene", "list").ExitCode);
        Assert.Equal(1, _host.Run("buildscene", "add", "Assets/None.scene").ExitCode);
        Assert.False(File.Exists(_host.PathOf(ListPath)));
    }

    [Fact]
    public void OutLeavesTheSourceUnchanged()
    {
        Run("add", "Assets/A.scene", "--out", "out/list.asset");
        Assert.False(File.Exists(_host.PathOf(ListPath)));
        Run("add", "Assets/A.scene");
        Run("add", "Assets/B.scene", "--out", "out/list.asset");

        Assert.Equal("A", Names());
        Assert.Equal(2, EditorBuildSettingsSerializer.ReadFile(_host.PathOf("out/list.asset")).Scenes.Count);
    }

    [Fact]
    public void RenameByCliRewritesTheList()
    {
        Run("add", "Assets/A.scene");
        var before = Assert.Single(EditorBuildSettingsSerializer.ReadFile(_host.PathOf(ListPath)).Scenes);

        Assert.Equal(0, _host.Run("asset", "rename", "Assets/A.scene", "Boss").ExitCode);

        Assert.Equal([before with { Path = "Assets/Boss.scene" }], EditorBuildSettingsSerializer.ReadFile(_host.PathOf(ListPath)).Scenes);
    }

    [Theory]
    [InlineData(true)]
    [InlineData(false)]
    public void RenameByCliSucceedsWhenTheListCannotBeRewritten(bool broken)
    {
        Run("add", "Assets/A.scene");
        if (broken)
        {
            Write(ListPath, "[broken");
        }
        else
        {
            File.SetAttributes(_host.PathOf(ListPath), FileAttributes.ReadOnly);
        }
        var before = CliTestHost.Hash(_host.PathOf(ListPath));

        var result = _host.Run("asset", "rename", "Assets/A.scene", "Boss");

        Assert.Equal(0, result.ExitCode);
        Assert.Equal("Assets/Boss.scene", (string)JsonNode.Parse(result.Output)!["path"]!);
        Assert.True(File.Exists(_host.PathOf("Assets/Boss.scene")));
        Assert.Contains(ListPath, Assert.Single(result.Error.Split('\n', StringSplitOptions.RemoveEmptyEntries)), StringComparison.Ordinal);
        Assert.Equal(before, CliTestHost.Hash(_host.PathOf(ListPath)));
    }

    [Fact]
    public void HelpListsTheFiveVerbs()
    {
        var commands = JsonNode.Parse(_host.Run("help", "--json").Output)!["commands"]!.AsArray();

        Assert.Equal(["list", "add", "remove", "move", "enable"],
            commands.Where(command => (string?)command!["group"] == "buildscene").Select(command => (string)command!["verb"]!));
    }
}
