using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.EditorBuildSettings;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Assets;
using Xunit;

namespace SDEngine.Editor.Tests.Inspector;

// 書き出すシーンの一覧の Inspector。
public sealed class EditorBuildSettingsInspectorTests : IDisposable
{
    private readonly AssetProject _files = new();
    private readonly UndoStack _undo = new();

    public EditorBuildSettingsInspectorTests()
    {
        foreach (var name in new[] { "A", "B", "C", "D" })
        {
            _files.Write($"Assets/{name}.scene");
        }
        _files.Database.Refresh();
    }

    public void Dispose() => _files.Dispose();

    private EditorBuildSettingsInspectorViewModel Create(params string[] names)
    {
        var scenes = names.Select(name => new EditorBuildSettingsScene(true, $"Assets/{name}.scene", _files.Guid($"Assets/{name}.scene"))).ToList();
        var document = new EditorBuildSettingsDocument(_files.Full(EditorBuildSettingsSerializer.AssetPath), scenes, _files.Database);
        return new EditorBuildSettingsInspectorViewModel(
            document, _undo, new AssetReferenceCatalog(_files.Database, new PhysicalAssetFileSystem(_files.Root)));
    }

    // 行の名前の並び。オフの行には - を付ける。
    private static string Names(EditorBuildSettingsInspectorViewModel view) =>
        string.Concat(view.Rows.Select(row => Path.GetFileNameWithoutExtension(row.Path) + (row.Enabled ? "" : "-")));

    [Theory]
    [InlineData("drop", "ABCD")]
    [InlineData("remove", "AC")]
    [InlineData("up", "ACB")]
    [InlineData("disable", "A-BC")]
    public void Each_edit_is_undone_once(string edit, string expected)
    {
        using var view = Create("A", "B", "C");
        switch (edit)
        {
            case "drop":
                Assert.True(view.Drop(new AssetDragData(_files.Guid("Assets/D.scene"), AssetDragData.MainAssetFileId, AssetTypeResolver.Scene)));
                break;
            case "remove":
                view.Rows[1].RemoveCommand.Execute(null);
                break;
            case "up":
                view.Rows[2].MoveUpCommand.Execute(null);
                break;
            default:
                view.Rows[0].Enabled = false;
                Assert.Equal([null, 0, 1], view.Rows.Select(row => row.BuildIndex));
                break;
        }
        Assert.Equal(expected, Names(view));
        Assert.EndsWith("*", view.Title, StringComparison.Ordinal);

        _undo.Undo();
        Assert.Equal("ABC", Names(view));
        Assert.False(_undo.CanUndo);

        _undo.Redo();
        Assert.Equal(expected, Names(view));
    }

    [Fact]
    public void The_ends_cannot_move_further()
    {
        using var view = Create("A", "B");

        Assert.Equal([false, true], view.Rows.Select(row => row.MoveUpCommand.CanExecute(null)));
        Assert.Equal([true, false], view.Rows.Select(row => row.MoveDownCommand.CanExecute(null)));
        view.Rows[0].MoveDownCommand.Execute(null);
        Assert.Equal("BA", Names(view));
    }

    [Fact]
    public void Only_scenes_in_the_table_are_accepted()
    {
        using var view = Create("A");
        var guid = _files.Guid("Assets/A.scene");

        Assert.False(view.Drop(null));
        Assert.False(view.Drop(new AssetDragData(guid, 1, AssetTypeResolver.Scene)));
        Assert.False(view.Drop(new AssetDragData(guid, AssetDragData.MainAssetFileId, AssetTypeResolver.Material)));
        Assert.False(view.Drop(new AssetDragData(AssetGuid.NewId(), AssetDragData.MainAssetFileId, AssetTypeResolver.Scene)));
        Assert.False(_undo.CanUndo);
    }

    [Fact]
    public void Row_without_a_path_keeps_its_number()
    {
        var document = EditorBuildSettingsSerializer.Read(
            "%YAML 1.1\n--- !u!1045 &1\nEditorBuildSettings:\n  m_Scenes:\n"
            + "  - enabled: 1\n    path: Assets/X.scene\n    guid: a1000000000000000000000000000001\n"
            + "  - enabled: 1\n    guid: a1000000000000000000000000000002\n"
            + "  - enabled: 1\n    path: Assets/Y.scene\n    guid: a1000000000000000000000000000003\n",
            database: _files.Database);
        using var view = new EditorBuildSettingsInspectorViewModel(
            document, _undo, new AssetReferenceCatalog(_files.Database, new PhysicalAssetFileSystem(_files.Root)));

        Assert.Equal([0, 1, 2], view.Rows.Select(row => row.BuildIndex));
        Assert.Equal(string.Empty, view.Rows[1].Path);
        Assert.True(view.Rows[1].IsMissing);
    }

    [Fact]
    public void Missing_row_is_marked()
    {
        using var view = Create("A", "B");
        var meta = _files.Read("Assets/B.scene.meta");
        File.Delete(_files.Full("Assets/B.scene"));
        File.Delete(_files.Full("Assets/B.scene.meta"));
        var notified = 0;
        view.Rows[1].PropertyChanged += (_, _) => notified++;

        _files.Database.Refresh();
        Assert.Equal([false, true], view.Rows.Select(row => row.IsMissing));
        Assert.Equal(1, notified);

        _files.Write("Assets/B.scene");
        _files.Write("Assets/B.scene.meta", meta);
        _files.Database.Refresh();
        Assert.Equal([false, false], view.Rows.Select(row => row.IsMissing));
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
        using var inspector = new InspectorViewModel(
            new SceneDocument(), new SelectionService(), _undo, SampleScenes.LoadSchema(), assetSelection: selection,
            editorBuildSettingsOpener: path => EditorBuildSettingsSerializer.TryReadFile(_files.Full(path)));

        Assert.Equal("Editor Build Settings", create.Items[^1].Header);
        var created = create.Execute(AssetKind.EditorBuildSettings)!.Value;

        Assert.Equal(EditorBuildSettingsSerializer.AssetPath, created.Path);
        Assert.Null(project.RenamingItem);
        Assert.IsType<EditorBuildSettingsInspectorViewModel>(inspector.AssetView);
        selection.Clear();
        Assert.Null(inspector.AssetView);
    }
}
