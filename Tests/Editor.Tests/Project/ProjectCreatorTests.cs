using System.Runtime.Versioning;
using System.Security.AccessControl;
using System.Security.Principal;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.Schema;
using Xunit;

namespace SDEngine.Editor.Tests.Project;

public sealed class ProjectCreatorTests : IDisposable
{
    private const string LeftoverText = "作りかけのフォルダを消せませんでした";

    private readonly string _location = Path.Combine(Path.GetTempPath(), "sdengine-project-creator-" + Guid.NewGuid().ToString("N"));
    private readonly SchemaDocument _schema = SampleScenes.LoadSchema();
    private readonly List<Action> _restores = [];

    public ProjectCreatorTests()
    {
        Directory.CreateDirectory(_location);
    }

    public void Dispose()
    {
        RestoreAccess();
        Directory.Delete(_location, recursive: true);
    }

    [Fact]
    public void Create_WritesOnlyTheBasicContents()
    {
        var result = Create("My Game");

        Assert.True(result.Succeeded, result.Message);
        Assert.Null(result.Message);
        var root = Path.Combine(_location, "My Game");
        Assert.Equal(root, result.Root);
        Assert.Equal(Path.Combine(root, "Assets", "Scenes", "SampleScene.scene"), result.ScenePath);
        // AssetDatabase.Refresh は足りない .meta を作るので、ここでは呼ばずに調べる。
        Assert.Equal(
            [
                "Assets/Scenes/SampleScene.scene",
                "Assets/Scenes/SampleScene.scene.meta",
                "Assets/Settings/DefaultPipeline.renderpipeline",
                "Assets/Settings/DefaultPipeline.renderpipeline.meta",
                "Assets/Settings/DefaultVolumeProfile.volumeprofile",
                "Assets/Settings/DefaultVolumeProfile.volumeprofile.meta",
            ],
            Relative(root, Directory.EnumerateFiles(root, "*", SearchOption.AllDirectories)));
        Assert.Equal(
            ["Assets", "Assets/Scenes", "Assets/Scripts", "Assets/Settings"],
            Relative(root, Directory.EnumerateDirectories(root, "*", SearchOption.AllDirectories)));
    }

    [Fact]
    public void Create_SceneHasMainCameraAndDirectionalLight()
    {
        var result = Create("Game");

        Assert.True(result.Succeeded, result.Message);
        var scene = new SceneDocument();
        new SceneSerializer(_schema).Load(result.ScenePath!, scene);
        var roots = scene.Roots.Select(id => scene.Find(id)!).ToList();
        Assert.Equal(
            ["Main Camera", "Directional Light"],
            roots.Select(entity => new EntityInfoView(entity.FindComponent(EntityInfoView.TypeName)!).Name));
        Assert.NotNull(roots[0].FindComponent("Camera"));
        Assert.Equal("Directional", roots[1].FindComponent("Light")?.Get("type")?.GetValue<string>());
    }

    [Fact]
    public void Create_PipelineReferencesTheProfileInTheGuidTable()
    {
        var result = Create("Game");

        Assert.True(result.Succeeded, result.Message);
        var database = new AssetDatabase(result.Root!);
        database.Refresh();
        var pipeline = RenderPipelineAssetSerializer.ReadFile(
            Path.Combine(result.Root!, "Assets", "Settings", "DefaultPipeline.renderpipeline"));
        Assert.True(AssetGuid.TryParse(pipeline.Values.DefaultVolumeProfile!.Guid, out var guid));
        Assert.True(database.TryGetPath(guid, out var path));
        Assert.Equal("Assets/Settings/DefaultVolumeProfile.volumeprofile", path);
    }

    [Fact]
    public void Create_TwiceWithTheSameName_GuidsDoNotOverlap()
    {
        var guids = new List<AssetGuid>();
        foreach (var folder in new[] { "a", "b" })
        {
            var location = Directory.CreateDirectory(Path.Combine(_location, folder)).FullName;
            var result = new ProjectCreator(_schema).Create(location, "Game");
            Assert.True(result.Succeeded, result.Message);
            guids.AddRange(Directory.EnumerateFiles(result.Root!, "*.meta", SearchOption.AllDirectories)
                .Select(path => MetaFile.Read(File.ReadAllText(path)).Guid));
        }

        Assert.Equal(6, guids.Count);
        Assert.Equal(6, guids.Distinct().Count());
    }

    [Theory]
    [InlineData("")]
    [InlineData(" ")]
    [InlineData("a/b")]
    [InlineData("a\\b")]
    [InlineData("a:b")]
    [InlineData("Game ")]
    [InlineData("Game.")]
    [InlineData("..")]
    [InlineData("CON")]
    [InlineData("con")]
    [InlineData("NUL.txt")]
    [InlineData("LPT9")]
    public void Create_WithAnUnusableName_CreatesNothing(string name)
    {
        var before = Snapshot();

        var result = Create(name);

        AssertFailed(result);
        Assert.Equal($"「{name}」はプロジェクトの名前に使えません", result.Message);
        Assert.Equal(before, Snapshot());
    }

    [Fact]
    public void Create_IntoANonEmptyFolder_CreatesNothing()
    {
        var root = Directory.CreateDirectory(Path.Combine(_location, "Game")).FullName;
        var note = WriteKeep(Path.Combine(root, "note.txt"));
        var before = Snapshot();

        var result = Create("Game");

        AssertFailed(result);
        Assert.Equal($"{root} はすでにあり、空のフォルダではありません", result.Message);
        Assert.Equal(before, Snapshot());
        Assert.Equal("keep", File.ReadAllText(note));
    }

    [Fact]
    public void Create_WhereAFileHasTheName_CreatesNothing()
    {
        var file = WriteKeep(Path.Combine(_location, "Game"));
        var before = Snapshot();

        var result = Create("Game");

        AssertFailed(result);
        Assert.Equal($"{file} はすでにあり、空のフォルダではありません", result.Message);
        Assert.Equal(before, Snapshot());
        Assert.Equal("keep", File.ReadAllText(file));
    }

    [Fact]
    public void Create_IntoAnEmptyFolder_Succeeds()
    {
        Directory.CreateDirectory(Path.Combine(_location, "Game"));

        var result = Create("Game");

        Assert.True(result.Succeeded, result.Message);
        Assert.True(File.Exists(result.ScenePath));
    }

    [Theory]
    [InlineData("empty")]
    [InlineData("relative")]
    [InlineData("missing")]
    [InlineData("file")]
    public void Create_WithAnUnusableLocation_CreatesNothing(string kind)
    {
        var file = WriteKeep(Path.Combine(_location, "file.txt"));
        var location = kind switch
        {
            "empty" => "",
            "relative" => ".",
            "missing" => Path.Combine(_location, "missing"),
            _ => file,
        };
        var before = Snapshot();

        var result = new ProjectCreator(_schema).Create(location, "Game");

        AssertFailed(result);
        Assert.Equal($"置き場所「{location}」は、すでにあるフォルダの絶対パスではありません", result.Message);
        Assert.Equal(before, Snapshot());
        Assert.False(Path.Exists(Path.GetFullPath("Game")));
        Assert.Equal("keep", File.ReadAllText(file));
    }

    [Fact]
    public void Create_WhenTheNameIsTooLong_ReturnsTheReason()
    {
        var name = new string('a', 256);
        var before = Snapshot();

        var result = Create(name);

        AssertCannotWrite(result, Path.Combine(_location, name));
        Assert.Equal(before, Snapshot());
    }

    [Fact]
    [SupportedOSPlatform("windows")]
    public void Create_WhenTheRootCannotBeListed_RemovesNothing()
    {
        var root = Path.Combine(_location, "Game");
        Directory.CreateDirectory(Path.Combine(root, "Assets"));
        var note = WriteKeep(Path.Combine(root, "Assets", "note.txt"));
        var before = Snapshot();
        Deny(root, FileSystemRights.ListDirectory, InheritanceFlags.None);

        var result = Create("Game");

        RestoreAccess();
        AssertCannotWrite(result, root);
        Assert.Equal(before, Snapshot());
        Assert.Equal("keep", File.ReadAllText(note));
    }

    [Theory]
    [InlineData(false)]
    [InlineData(true)]
    [SupportedOSPlatform("windows")]
    public void Create_WhenFilesCannotBeWritten_RemovesOnlyWhatItCreated(bool rootExists)
    {
        var root = Path.Combine(_location, "Game");
        if (rootExists)
        {
            Directory.CreateDirectory(root);
        }
        var before = Snapshot();
        // フォルダは作れてファイルは書けないので、フォルダを作ったあとで失敗する。
        Deny(_location, FileSystemRights.CreateFiles, InheritanceFlags.ContainerInherit);

        var result = Create("Game");

        AssertCannotWrite(result, root);
        Assert.Equal(before, Snapshot());
        Assert.Equal(rootExists, Directory.Exists(root));
    }

    [Fact]
    [SupportedOSPlatform("windows")]
    public void Create_WhenAssetsCannotBeCreated_KeepsTheEmptyRoot()
    {
        var root = Directory.CreateDirectory(Path.Combine(_location, "Game")).FullName;
        var before = Snapshot();
        Deny(root, FileSystemRights.CreateDirectories, InheritanceFlags.None);

        var result = Create("Game");

        AssertCannotWrite(result, root);
        Assert.Equal(before, Snapshot());
        Assert.True(Directory.Exists(root));
    }

    [Theory]
    [InlineData(false)]
    [InlineData(true)]
    [SupportedOSPlatform("windows")]
    public void Create_WhenCleanupFails_AppendsTheLeftoverPath(bool rootExists)
    {
        var root = Path.Combine(_location, "Game");
        if (rootExists)
        {
            Directory.CreateDirectory(root);
        }
        var leftover = rootExists ? Path.Combine(root, "Assets") : root;
        Deny(
            _location,
            FileSystemRights.CreateFiles | FileSystemRights.Delete | FileSystemRights.DeleteSubdirectoriesAndFiles,
            InheritanceFlags.ContainerInherit);

        var result = Create("Game");

        AssertFailed(result);
        Assert.StartsWith($"{root} に書けません: ", result.Message, StringComparison.Ordinal);
        Assert.EndsWith($"{LeftoverText}: {leftover}", result.Message, StringComparison.Ordinal);
        Assert.True(Directory.Exists(leftover));
    }

    private ProjectCreateResult Create(string name) => new ProjectCreator(_schema).Create(_location, name);

    private static void AssertFailed(ProjectCreateResult result)
    {
        Assert.False(result.Succeeded);
        Assert.Null(result.Root);
        Assert.Null(result.ScenePath);
    }

    private static void AssertCannotWrite(ProjectCreateResult result, string root)
    {
        AssertFailed(result);
        Assert.StartsWith($"{root} に書けません: ", result.Message, StringComparison.Ordinal);
        Assert.DoesNotContain(LeftoverText, result.Message, StringComparison.Ordinal);
    }

    private static string WriteKeep(string path)
    {
        File.WriteAllText(path, "keep");
        return path;
    }

    private List<string> Snapshot()
    {
        return Relative(_location, Directory.EnumerateFileSystemEntries(_location, "*", SearchOption.AllDirectories));
    }

    private static List<string> Relative(string root, IEnumerable<string> paths)
    {
        return paths.Select(path => Path.GetRelativePath(root, path).Replace('\\', '/')).Order(StringComparer.Ordinal).ToList();
    }

    [SupportedOSPlatform("windows")]
    private void Deny(string folder, FileSystemRights rights, InheritanceFlags inheritance)
    {
        using var identity = WindowsIdentity.GetCurrent();
        var rule = new FileSystemAccessRule(identity.User!, rights, inheritance, PropagationFlags.None, AccessControlType.Deny);
        var directory = new DirectoryInfo(folder);
        var security = directory.GetAccessControl(AccessControlSections.Access);
        security.AddAccessRule(rule);
        directory.SetAccessControl(security);
        _restores.Add(() =>
        {
            var current = directory.GetAccessControl(AccessControlSections.Access);
            current.RemoveAccessRuleSpecific(rule);
            directory.SetAccessControl(current);
        });
    }

    // 拒否が残っていると、一時フォルダを消せない。
    private void RestoreAccess()
    {
        _restores.ForEach(restore => restore());
        _restores.Clear();
    }
}
