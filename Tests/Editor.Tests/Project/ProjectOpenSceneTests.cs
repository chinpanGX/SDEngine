using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Shell;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Project;

// Project の .scene の項目のダブルクリックで、そのシーンを開く（保存の確認、読めないファイル）
public sealed class ProjectOpenSceneTests : IDisposable
{
    private const string ScenePath = "Assets/Scenes/Level.scene";

    private readonly string _root = Path.Combine(Path.GetTempPath(), "sdengine-projopen-" + Guid.NewGuid().ToString("N"));
    private readonly Core.Schema.SchemaDocument _schema = SampleScenes.LoadSchema();
    private readonly Core.Data.SceneDocument _scene;
    private readonly SceneSerializer _serializer;
    private readonly FakeDialogs _dialogs = new();
    private readonly SceneFileCommands _commands;
    private readonly ProjectViewModel _project;
    private readonly List<string> _failures = [];

    public ProjectOpenSceneTests()
    {
        Directory.CreateDirectory(Path.Combine(_root, "Assets", "Scenes"));
        _scene = SampleScenes.ThreeLevelHierarchy(_schema);
        _serializer = new SceneSerializer(_schema);
        var assets = new DirtyAssetTracker();
        var save = new SaveService(_scene, _serializer, assets, _dialogs);
        var guard = new UnsavedChangesGuard(_scene, assets, _dialogs, save);
        _commands = new SceneFileCommands(_scene, _serializer, save, guard, _dialogs, new UndoStack(), new SelectionService());
        _commands.Failed += _failures.Add;
        _project = new ProjectViewModel(new InMemoryAssetFileSystem(ScenePath))
        {
            OpenScene = path => _commands.OpenSceneAt(Path.Combine(_root, path)),
        };
        _project.NavigateCommand.Execute("Assets/Scenes");
    }

    public void Dispose()
    {
        Directory.Delete(_root, recursive: true);
    }

    private sealed class FakeDialogs : ISceneFileDialogs, IUnsavedChangesPrompt
    {
        public UnsavedChoice Choice { get; set; } = UnsavedChoice.Cancel;

        public int Confirmations { get; private set; }

        public string? AskSavePath(string? currentPath) => null;

        public string? AskOpenPath() => null;

        public UnsavedChoice Ask(string? sceneName, IReadOnlyList<string> unsavedAssetNames)
        {
            Confirmations++;
            return Choice;
        }
    }

    private string FullScenePath => Path.GetFullPath(Path.Combine(_root, ScenePath));

    private void WriteValidScene()
    {
        _serializer.Save(SampleScenes.TimeOfDayBasic(_schema), FullScenePath);
    }

    private void DoubleClickScene()
    {
        _project.Items.Single(item => item.RelativePath == ScenePath).OpenCommand.Execute(null);
    }

    [Fact]   // 1
    public void DoubleClickSceneOpensIt()
    {
        WriteValidScene();
        _scene.MarkSaved();

        DoubleClickScene();

        Assert.Equal(0, _dialogs.Confirmations);
        Assert.Equal(2, _scene.EntityCount);
        Assert.True(_scene.Contains(SampleScenes.SunId));
        Assert.True(_scene.Contains(SampleScenes.ClockId));
        Assert.Equal(FullScenePath, _scene.FilePath);
        Assert.Empty(_failures);
    }

    [Theory]   // 2
    [InlineData(UnsavedChoice.Cancel, false)]
    [InlineData(UnsavedChoice.DontSave, true)]
    public void UnsavedChangesAreConfirmedFirst(UnsavedChoice choice, bool opens)
    {
        WriteValidScene();
        var before = _scene.FilePath;
        _dialogs.Choice = choice;

        DoubleClickScene();

        Assert.Equal(1, _dialogs.Confirmations);
        Assert.Equal(opens, _scene.Contains(SampleScenes.SunId));
        Assert.Equal(!opens, _scene.Contains(SampleScenes.RootId));
        Assert.Equal(opens ? FullScenePath : before, _scene.FilePath);
    }

    [Fact]   // 3
    public void BrokenSceneKeepsCurrentAndReportsOnce()
    {
        File.WriteAllText(FullScenePath, "entities: [ {broken");
        _scene.MarkSaved();
        var before = _scene.FilePath;

        DoubleClickScene();

        Assert.Equal(3, _scene.EntityCount);
        Assert.True(_scene.Contains(SampleScenes.RootId));
        Assert.Equal(before, _scene.FilePath);
        Assert.Single(_failures);
    }
}
