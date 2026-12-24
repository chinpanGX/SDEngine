using System.ComponentModel;
using SDEngine.Editor.Core.Hub;
using Xunit;

namespace SDEngine.Editor.Tests.Hub;

/// <summary>Hub の一覧、New、Open、除外。Editor.exe の起動とフォルダの選択は偽物。</summary>
public sealed class HubViewModelTests : IDisposable
{
    private readonly HubFixture _fixture = new();
    private readonly string _a;
    private readonly string _b;

    public HubViewModelTests()
    {
        _a = _fixture.AddProject("A");
        _b = _fixture.AddProject("B");
        _fixture.WriteList(
            (_b, new DateTimeOffset(2026, 12, 19, 9, 0, 0, TimeSpan.Zero)),
            (_a, new DateTimeOffset(2026, 12, 1, 0, 30, 0, TimeSpan.Zero)));
    }

    public void Dispose() => _fixture.Dispose();

    [Fact]
    public void Projects_ShowNamePathAndLocalTime()
    {
        var hub = _fixture.CreateHub();

        Assert.Equal(["B", "A"], hub.Projects.Select(item => item.Name));
        Assert.Equal([_b.Replace('\\', '/'), _a.Replace('\\', '/')], hub.Projects.Select(item => item.PathText));
        Assert.Equal(["2026-12-19 18:00", "2026-12-01 09:30"], hub.Projects.Select(item => item.LastOpenedText));
    }

    [Fact]
    public void Open_LaunchesTheEditorAndMovesTheItemToTop()
    {
        var hub = _fixture.CreateHub();

        hub.OpenCommand.Execute(Item(hub, _a));

        Assert.Equal(["--project", _a, .. HubFixture.CommonArguments], Assert.Single(_fixture.Launcher.Calls));
        Assert.Equal([_a, _b], Roots(hub));
        Assert.Equal("2026-12-24 10:02", hub.Projects[0].LastOpenedText);
        Assert.Equal([_a, _b], SavedRoots());
        Assert.Equal(_fixture.Clock.Now, ProjectList.Load(_fixture.ProjectsFile).Entries[0].LastOpened);
        Assert.Null(hub.Message);
    }

    [Fact]
    public void Open_WhenTheEditorCannotStart_KeepsTheList()
    {
        var hub = _fixture.CreateHub();
        _fixture.Launcher.Error = new Win32Exception(2);

        AssertKeepsTheList(hub, () => hub.OpenCommand.Execute(Item(hub, _a)));

        Assert.Equal($"Editor.exe を起動できません: {_fixture.Launcher.Error.Message}", hub.Message);
    }

    [Fact]
    public void Create_LaunchesWithTheProjectAndTheScene()
    {
        var hub = _fixture.CreateHub();

        Assert.True(hub.Create(_fixture.Root, "New Game"));

        var root = _fixture.PathOf("New Game");
        var scene = Path.Combine(root, "Assets", "Scenes", "SampleScene.scene");
        Assert.True(File.Exists(scene));
        Assert.Equal(["--project", root, "--scene", scene, .. HubFixture.CommonArguments], Assert.Single(_fixture.Launcher.Calls));
        Assert.Equal([root, _b, _a], Roots(hub));
        Assert.Equal([root, _b, _a], SavedRoots());
    }

    [Fact]
    public void Create_WhenItCannotBeCreated_KeepsTheList()
    {
        var hub = _fixture.CreateHub();

        AssertKeepsTheList(hub, () => Assert.False(hub.Create(_fixture.Root, "CON")));

        Assert.Empty(_fixture.Launcher.Calls);
        Assert.Equal("「CON」はプロジェクトの名前に使えません", hub.Message);
    }

    [Fact]
    public void Create_WhenTheEditorCannotStart_KeepsTheFolderAndTheList()
    {
        var hub = _fixture.CreateHub();
        _fixture.Launcher.Error = new Win32Exception(2);

        AssertKeepsTheList(hub, () => Assert.True(hub.Create(_fixture.Root, "New Game")));

        var root = _fixture.PathOf("New Game");
        Assert.True(File.Exists(Path.Combine(root, "Assets", "Scenes", "SampleScene.scene")));
        Assert.Equal($"{root} を作りましたが、Editor.exe を起動できません: {_fixture.Launcher.Error.Message}", hub.Message);
    }

    [Theory]
    [InlineData(null)]
    [InlineData("{")]
    [InlineData("{}")]
    public void Create_WhenTheSchemaCannotBeRead_CreatesNothing(string? schema)
    {
        _fixture.SchemaPath = _fixture.PathOf("schema.json");
        if (schema is not null)
        {
            File.WriteAllText(_fixture.SchemaPath, schema);
        }
        var hub = _fixture.CreateHub();

        AssertKeepsTheList(hub, () => Assert.False(hub.Create(_fixture.Root, "New Game")));

        Assert.StartsWith("型情報 schema.json を読めません: ", hub.Message);
        Assert.False(Directory.Exists(_fixture.PathOf("New Game")));
        Assert.Empty(_fixture.Launcher.Calls);
    }

    [Fact]
    public void OpenFolder_WithoutAssets_ShowsTheReason()
    {
        var hub = _fixture.CreateHub();
        var folder = _fixture.PathOf("C");
        Directory.CreateDirectory(folder);
        _fixture.Picker.Folder = folder;

        AssertKeepsTheList(hub, () => hub.OpenFolderCommand.Execute(null));

        Assert.Empty(_fixture.Launcher.Calls);
        Assert.Equal($"{folder} には Assets/ が無いので、プロジェクトとして開けません", hub.Message);
    }

    [Fact]
    public void OpenFolder_Twice_KeepsOneItem()
    {
        var hub = _fixture.CreateHub();
        var folder = _fixture.AddProject("d");
        _fixture.Picker.Folder = folder;
        hub.OpenFolderCommand.Execute(null);
        _fixture.Clock.Now += TimeSpan.FromMinutes(1);
        _fixture.Picker.Folder = folder.ToUpperInvariant() + "\\";

        hub.OpenFolderCommand.Execute(null);

        Assert.Equal(2, _fixture.Launcher.Calls.Count);
        Assert.Equal([folder.ToUpperInvariant(), _b, _a], Roots(hub));
        Assert.Equal("2026-12-24 10:03", hub.Projects[0].LastOpenedText);
    }

    [Fact]
    public void OpenFolder_WhenCancelled_DoesNothing()
    {
        var hub = _fixture.CreateHub();

        AssertKeepsTheList(hub, () => hub.OpenFolderCommand.Execute(null));

        Assert.Empty(_fixture.Launcher.Calls);
        Assert.Null(hub.Message);
    }

    [Fact]
    public void Remove_KeepsTheFolder()
    {
        var keep = Path.Combine(_a, "Assets", "keep.txt");
        File.WriteAllText(keep, "x");
        var hub = _fixture.CreateHub();

        hub.RemoveCommand.Execute(Item(hub, _a));

        Assert.Equal([_b], Roots(hub));
        Assert.Equal([_b], SavedRoots());
        Assert.True(File.Exists(keep));
        Assert.Empty(_fixture.Launcher.Calls);
    }

    [Fact]
    public void Open_WhenTheFolderIsGone_DoesNotLaunch()
    {
        var hub = _fixture.CreateHub();
        var item = Item(hub, _a);
        Directory.Delete(_a, recursive: true);

        AssertKeepsTheList(hub, () => hub.OpenCommand.Execute(item));

        Assert.Empty(_fixture.Launcher.Calls);
        Assert.Equal($"{_a} が見つかりません", hub.Message);
        Assert.True(item.IsMissing);
        Assert.Contains(item, hub.Projects);
        Assert.False(hub.OpenCommand.CanExecute(item));
        Assert.EndsWith("  (missing)", item.PathText);
    }

    [Fact]
    public void RefreshMissing_FollowsTheFolder()
    {
        var hub = _fixture.CreateHub();
        var item = Item(hub, _a);
        var notified = 0;
        hub.OpenCommand.CanExecuteChanged += (_, _) => ++notified;
        var changed = new List<string?>();
        item.PropertyChanged += (_, e) => changed.Add(e.PropertyName);

        Directory.Delete(_a, recursive: true);
        hub.RefreshMissing();

        Assert.True(item.IsMissing);
        Assert.False(hub.OpenCommand.CanExecute(item));
        Assert.True(notified > 0);
        Assert.Contains(nameof(HubProjectItem.IsMissing), changed);
        Assert.Contains(nameof(HubProjectItem.PathText), changed);

        notified = 0;
        _fixture.AddProject("A");
        hub.RefreshMissing();

        Assert.False(item.IsMissing);
        Assert.True(hub.OpenCommand.CanExecute(item));
        Assert.True(notified > 0);
        Assert.False(Item(hub, _b).IsMissing);
    }

    [Fact]
    public void Open_WhenTheListCannotBeSaved_ShowsTheReason()
    {
        var hub = _fixture.CreateHub();
        Directory.CreateDirectory(_fixture.ProjectsFile + ".tmp");
        var original = File.ReadAllBytes(_fixture.ProjectsFile);

        hub.OpenCommand.Execute(Item(hub, _a));

        Assert.Single(_fixture.Launcher.Calls);
        Assert.StartsWith("プロジェクトの一覧を保存できません: ", hub.Message);
        Assert.Equal([_a, _b], Roots(hub));
        Assert.Equal(original, File.ReadAllBytes(_fixture.ProjectsFile));
    }

    [Fact]
    public void TwoHubs_KeepTheItemsOfBoth()
    {
        var first = _fixture.CreateHub();
        var second = _fixture.CreateHub();
        var c = _fixture.AddProject("C");
        var d = _fixture.AddProject("D");
        _fixture.Picker.Folder = c;
        first.OpenFolderCommand.Execute(null);
        Directory.Delete(c, recursive: true);
        _fixture.Picker.Folder = d;

        second.OpenFolderCommand.Execute(null);

        Assert.Equal([d, c, _b, _a], SavedRoots());
        Assert.Equal([d, c, _b, _a], Roots(second));
        Assert.True(Item(second, c).IsMissing);

        first.RemoveCommand.Execute(Item(first, _a));

        Assert.Equal([d, c, _b], SavedRoots());
        Assert.Equal([d, c, _b], Roots(first));
        Assert.Null(first.Message);
        Assert.Null(second.Message);
    }

    [Fact]
    public void Open_WhenTheListBecameBroken_KeepsTheBrokenFile()
    {
        var hub = _fixture.CreateHub();
        File.WriteAllText(_fixture.ProjectsFile, "{");

        hub.OpenCommand.Execute(Item(hub, _a));

        Assert.Single(_fixture.Launcher.Calls);
        Assert.Equal("{", File.ReadAllText(_fixture.ProjectsFile + ".bak"));
        Assert.Equal([_a], Roots(hub));
        Assert.Equal([_a], SavedRoots());
        Assert.StartsWith("プロジェクトの一覧が壊れていたので、", hub.Message);
    }

    [Fact]
    public void Open_WhenTheListIsLocked_DoesNotOverwriteIt()
    {
        var hub = _fixture.CreateHub();
        var original = File.ReadAllBytes(_fixture.ProjectsFile);
        using (new FileStream(_fixture.ProjectsFile, FileMode.Open, FileAccess.Read, FileShare.None))
        {
            hub.OpenCommand.Execute(Item(hub, _a));
        }

        Assert.Single(_fixture.Launcher.Calls);
        Assert.StartsWith("プロジェクトの一覧を読めないので、今回は一覧を保存しません: ", hub.Message);
        Assert.Equal([_a], Roots(hub));
        Assert.Equal(original, File.ReadAllBytes(_fixture.ProjectsFile));
        Assert.False(File.Exists(_fixture.ProjectsFile + ".bak"));

        _fixture.Picker.Folder = _b;
        hub.OpenFolderCommand.Execute(null);

        Assert.Equal([_b, _a], Roots(hub));
        Assert.Equal([_b, _a], SavedRoots());
        Assert.Equal("2026-12-01 09:30", hub.Projects[1].LastOpenedText);
        Assert.Null(hub.Message);
    }

    private static HubProjectItem Item(HubViewModel hub, string root) => hub.Projects.Single(item => item.Root == root);

    private static string[] Roots(HubViewModel hub) => [.. hub.Projects.Select(item => item.Root)];

    private string[] SavedRoots() => [.. ProjectList.Load(_fixture.ProjectsFile).Entries.Select(entry => entry.Path)];

    // 画面の一覧の並びと、ファイルのバイト列の両方が、前と同じ。
    private void AssertKeepsTheList(HubViewModel hub, Action action)
    {
        var roots = Roots(hub);
        Assert.Equal([_b, _a], roots);
        var bytes = File.ReadAllBytes(_fixture.ProjectsFile);
        action();
        Assert.Equal(roots, Roots(hub));
        Assert.Equal(bytes, File.ReadAllBytes(_fixture.ProjectsFile));
    }
}
