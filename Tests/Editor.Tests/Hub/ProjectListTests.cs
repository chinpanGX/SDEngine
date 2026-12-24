using System.Text.Json;
using SDEngine.Editor.Core.Hub;
using Xunit;

namespace SDEngine.Editor.Tests.Hub;

/// <summary>プロジェクトの一覧の保存と読み込み。読めないファイルの中身を失わない。</summary>
public sealed class ProjectListTests : IDisposable
{
    private static readonly DateTimeOffset s_opened = new(2026, 12, 19, 9, 0, 0, TimeSpan.Zero);

    private readonly HubFixture _fixture = new();

    private string ProjectsFile => _fixture.ProjectsFile;

    public void Dispose() => _fixture.Dispose();

    [Fact]
    public void SaveAndLoad_KeepsTheList()
    {
        var file = Path.Combine(_fixture.PathOf("new"), "Projects.json");
        var list = ProjectList.Load(file);
        list.MoveToTop("C:\\Games\\MyGame", s_opened.AddTicks(1234567));
        list.MoveToTop("D:\\My ゲーム", new DateTimeOffset(2026, 12, 20, 9, 0, 0, TimeSpan.FromHours(9)).AddTicks(7));
        list.Save();

        var loaded = ProjectList.Load(file);

        Assert.Equal(["D:\\My ゲーム", "C:\\Games\\MyGame"], loaded.Entries.Select(entry => entry.Path));
        Assert.Equal(list.Entries, loaded.Entries);
        Assert.Null(loaded.Warning);
        Assert.False(File.Exists(file + ".tmp"));
        using var json = JsonDocument.Parse(File.ReadAllText(file));
        var root = Assert.Single(json.RootElement.EnumerateObject());
        Assert.Equal("projects", root.Name);
        Assert.Equal(2, root.Value.GetArrayLength());
        Assert.All(root.Value.EnumerateArray(), entry =>
        {
            Assert.Equal(["path", "lastOpened"], entry.EnumerateObject().Select(property => property.Name));
            Assert.EndsWith("+00:00", entry.GetProperty("lastOpened").GetString());
        });
    }

    [Fact]
    public void Load_WhenTheFileIsMissing_IsEmpty()
    {
        var list = ProjectList.Load(ProjectsFile);

        Assert.Empty(list.Entries);
        Assert.Null(list.Warning);
        Assert.False(File.Exists(ProjectsFile));
    }

    [Theory]
    [InlineData("{")]
    [InlineData("")]
    [InlineData("null")]
    [InlineData("{}")]
    [InlineData("""{"projects":null}""")]
    [InlineData("""{"projects":[null]}""")]
    [InlineData("""{"projects":[{"path":"Games/A","lastOpened":"2026-12-19T09:00:00+00:00"}]}""")]
    [InlineData("""{"projects":[{"path":"C:\\Games\\A"}]}""")]
    public void Load_WhenTheFileIsBroken_KeepsTheOriginal(string content)
    {
        File.WriteAllText(ProjectsFile, content);
        var original = File.ReadAllBytes(ProjectsFile);

        var list = ProjectList.Load(ProjectsFile);

        Assert.Empty(list.Entries);
        Assert.Equal($"プロジェクトの一覧が壊れていたので、空の一覧で始めます。元のファイルは {ProjectsFile}.bak です", list.Warning);
        Assert.False(File.Exists(ProjectsFile));
        Assert.Equal(original, File.ReadAllBytes(ProjectsFile + ".bak"));

        list.MoveToTop("C:\\Games\\B", s_opened);
        list.Save();

        Assert.Equal([new ProjectEntry("C:\\Games\\B", s_opened)], ProjectList.Load(ProjectsFile).Entries);
        Assert.Equal(original, File.ReadAllBytes(ProjectsFile + ".bak"));
    }

    [Fact]
    public void Load_WhenABackupExists_KeepsBoth()
    {
        File.WriteAllText(ProjectsFile + ".bak", "old");
        File.WriteAllText(ProjectsFile, "{");

        ProjectList.Load(ProjectsFile);

        Assert.Equal("old", File.ReadAllText(ProjectsFile + ".bak"));
        Assert.Equal("{", File.ReadAllText(ProjectsFile + ".bak2"));
    }

    [Fact]
    public void Load_WhenTheFileIsLocked_DoesNotTouchIt()
    {
        _fixture.WriteList(("C:\\Games\\A", s_opened));
        var original = File.ReadAllBytes(ProjectsFile);
        ProjectList list;
        using (new FileStream(ProjectsFile, FileMode.Open, FileAccess.Read, FileShare.None))
        {
            list = ProjectList.Load(ProjectsFile);
        }

        Assert.Empty(list.Entries);
        Assert.StartsWith("プロジェクトの一覧を読めないので、今回は一覧を保存しません: ", list.Warning);
        Assert.False(File.Exists(ProjectsFile + ".bak"));

        list.MoveToTop("C:\\Games\\B", s_opened);
        list.Save();

        Assert.Equal(original, File.ReadAllBytes(ProjectsFile));
    }
}
