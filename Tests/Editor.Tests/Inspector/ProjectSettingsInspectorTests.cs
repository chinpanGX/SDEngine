using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.ProjectSettings;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests;

// 会社名、製品名、版の Inspector。
public sealed class ProjectSettingsInspectorTests : IDisposable
{
    private const string Root = "C:/Work/MyGame";

    private readonly AssetProject _files = new();
    private readonly UndoStack _undo = new();

    public void Dispose() => _files.Dispose();

    [Fact]
    public void EditingEachField_IsOneUndo()
    {
        var initial = new ProjectSettings { CompanyName = "A", ProductName = "B", Version = "1" };
        var changed = new ProjectSettings { CompanyName = "会社", ProductName = "ゲーム", Version = "1.2.3" };
        var document = new ProjectSettingsDocument("Assets/Settings/ProjectSettings.asset", initial);
        using var view = new ProjectSettingsInspectorViewModel(document, _undo, Root);

        view.CompanyName = changed.CompanyName;
        view.ProductName = changed.ProductName;
        view.Version = changed.Version;
        // 欄に出ている値と同じなら、Undo を積まない。
        view.Version = changed.Version;
        Assert.Equal(changed, document.Settings);
        Assert.Equal("ProjectSettings*", view.Title);

        var notified = new List<string?>();
        view.PropertyChanged += (_, e) => notified.Add(e.PropertyName);
        for (var i = 0; i < 3; i++)
        {
            _undo.Undo();
        }
        Assert.False(_undo.CanUndo);
        Assert.Equal(initial, document.Settings);
        Assert.Equal("ProjectSettings", view.Title);
        Assert.Superset(new HashSet<string?> { nameof(view.CompanyName), nameof(view.ProductName), nameof(view.Version) }, notified.ToHashSet());

        for (var i = 0; i < 3; i++)
        {
            _undo.Redo();
        }
        Assert.False(_undo.CanRedo);
        Assert.Equal(changed, document.Settings);
    }

    [Fact]
    public void EmptyInput_WritesTheDefault()
    {
        var document = new ProjectSettingsDocument();
        using var view = new ProjectSettingsInspectorViewModel(document, _undo, Root);
        Assert.Equal("MyGame", view.ProductName);
        view.CompanyName = view.ProductName = view.Version = "X";
        Assert.Equal(new ProjectSettings { CompanyName = "X", ProductName = "X", Version = "X" }, document.Settings);

        view.CompanyName = view.ProductName = view.Version = "";

        Assert.Equal(new ProjectSettings { CompanyName = "DefaultCompany", ProductName = "MyGame", Version = "0.1.0" }, document.Settings);
    }

    // 空の製品名のアセットで、ほかの欄を変えても、製品名は書かない。
    [Fact]
    public void EditingAnotherField_KeepsTheEmptyProductName()
    {
        var document = new ProjectSettingsDocument();
        using var view = new ProjectSettingsInspectorViewModel(document, _undo, Root);

        view.ProductName = "MyGame";
        view.ProductName = "";
        Assert.False(_undo.CanUndo);
        view.Version = "2.0.0";

        Assert.Equal("2.0.0", document.Settings.Version);
        Assert.Empty(document.Settings.ProductName);
    }

    [Fact]
    public void Notice_TellsTheDataIsNotRead()
    {
        using var view = new ProjectSettingsInspectorViewModel(new ProjectSettingsDocument(), _undo, Root);

        Assert.Contains("前のデータは読まれません", view.Notice);
    }

    [Fact]
    public void Create_menu_shows_the_asset_in_the_inspector()
    {
        _files.MakeFolder("Assets/Profiles");
        _files.Database.Refresh();
        var project = new ProjectViewModel(new PhysicalAssetFileSystem(_files.Root), ProjectViewModel.DefaultRoot, _files.Database, _files.Logs);
        project.NavigateCommand.Execute("Assets/Profiles");
        var selection = new AssetSelectionService();
        var create = new CreateAssetViewModel(new AssetFactory(_files.Database, SampleScenes.LoadSchema()), project, selection);
        InspectorViewModel MakeInspector() => new(
            new SceneDocument(), new SelectionService(), _undo, SampleScenes.LoadSchema(), assetSelection: selection,
            projectSettingsOpener: path => ProjectSettingsSerializer.TryReadFile(_files.Full(path)) is { } document
                ? new ProjectSettingsInspectorViewModel(document, _undo, _files.Root)
                : null);
        using var inspector = MakeInspector();

        Assert.Contains(create.Items, item => item.Kind == AssetKind.ProjectSettings && item.Header == "Project Settings");
        var created = create.Execute(AssetKind.ProjectSettings)!.Value;

        Assert.Equal("Assets/Settings/ProjectSettings.asset", created.Path);
        Assert.True(_files.Exists(created.Path + ".meta"));
        var document = ProjectSettingsSerializer.ReadFile(_files.Full(created.Path));
        Assert.Equal(Path.GetFileName(_files.Root), document.Settings.ProductName);
        var first = Assert.IsType<ProjectSettingsInspectorViewModel>(inspector.AssetView);

        inspector.Refresh();
        Assert.NotSame(first, Assert.IsType<ProjectSettingsInspectorViewModel>(inspector.AssetView));

        using (var second = MakeInspector())
        {
            Assert.IsType<ProjectSettingsInspectorViewModel>(second.AssetView);
        }

        ProjectSettingsCommands.Set(document, "Change Version", settings => settings with { Version = "9.9.9" }).Do();
        document.Save();
        project.NavigateCommand.Execute("Assets/Settings");
        Assert.Equal(created.Path, create.Execute(AssetKind.ProjectSettings)!.Value.Path);
        Assert.Equal("9.9.9", ProjectSettingsSerializer.ReadFile(_files.Full(created.Path)).Settings.Version);
        Assert.Single(Directory.GetFiles(_files.Full("Assets/Settings"), "*.asset"));
        Assert.Null(project.RenamingItem);

        selection.Clear();
        Assert.Null(inspector.AssetView);
    }
}
