using System.ComponentModel;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.PhysicsManager;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests;

// 物理の設定のアセット: Inspector で値を変えて保存するとファイルの値が変わり、Undo で戻る。
public sealed class PhysicsManagerInspectorTests : IDisposable
{
    private readonly AssetProject _files = new();
    private readonly UndoStack _undo = new();

    public void Dispose()
    {
        _files.Dispose();
    }

    private static LayerCollisionCell Cell(PhysicsManagerInspectorViewModel view, int row, int column)
    {
        return view.MatrixRows.SelectMany(r => r.Cells).Single(cell => cell.Row.Index == row && cell.Column.Index == column);
    }

    private static List<string?> Record(INotifyPropertyChanged source)
    {
        var names = new List<string?>();
        source.PropertyChanged += (_, e) => names.Add(e.PropertyName);
        return names;
    }

    [Fact]
    public void Editing_and_saving_changes_the_file_and_undo_restores_it()
    {
        var created = new AssetFactory(_files.Database, SampleScenes.LoadSchema()).Create(AssetKind.PhysicsManager, "Assets");
        var path = _files.Full(created.Path);
        var document = PhysicsManagerAssetSerializer.ReadFile(path);
        using var view = new PhysicsManagerInspectorViewModel(document, _undo);

        view.GravityY = -5f;
        view.FixedTimestep = 0.01f;
        Cell(view, 0, 4).Collides = false;
        Assert.EndsWith("*", view.Title, StringComparison.Ordinal);
        document.Save();

        var saved = PhysicsManagerAssetSerializer.ReadFile(path).Settings;
        Assert.Equal(-5f, saved.Gravity.Y);
        Assert.Equal(0.01f, saved.FixedTimestep);
        for (var a = 0; a < 32; a++)
        {
            for (var b = 0; b < 32; b++)
            {
                Assert.Equal((a, b) is not ((0, 4) or (4, 0)), saved.CanLayersCollide(a, b));
            }
        }
        Assert.Equal(0xFFFFFFEFu, saved.LayerCollisionMatrix[0]);
        Assert.Equal(0xFFFFFFFEu, saved.LayerCollisionMatrix[4]);

        _undo.Undo();
        _undo.Undo();
        _undo.Undo();
        Assert.False(_undo.CanUndo);
        document.Save();
        Assert.Equal(PhysicsManagerSettings.Default, PhysicsManagerAssetSerializer.ReadFile(path).Settings);
    }

    [Fact]
    public void Fixed_timestep_is_clamped()
    {
        using var view = new PhysicsManagerInspectorViewModel(new PhysicsManagerAssetDocument(), _undo);

        view.FixedTimestep = 0f;
        Assert.Equal(0.001f, view.FixedTimestep);
        view.FixedTimestep = 1f;
        Assert.Equal(0.3333333f, view.FixedTimestep);

        // 受けない値と、収めたら今と同じになる値は、今の値を欄に出し直すだけにする。
        var notified = Record(view);
        foreach (var value in new[] { float.NaN, float.PositiveInfinity, 2f })
        {
            notified.Clear();
            view.FixedTimestep = value;
            Assert.Equal(0.3333333f, view.FixedTimestep);
            Assert.Equal([nameof(view.FixedTimestep)], notified);
        }

        _undo.Undo();
        _undo.Undo();
        Assert.False(_undo.CanUndo);
        Assert.Equal(0.02f, view.FixedTimestep);
    }

    [Fact]
    public void Matrix_is_a_triangle_of_named_layers()
    {
        using var view = new PhysicsManagerInspectorViewModel(new PhysicsManagerAssetDocument(), _undo);

        Assert.Equal([0, 1, 2, 4, 5], view.MatrixRows.Select(row => row.Layer.Index));
        Assert.Equal([5, 4, 2, 1, 0], view.MatrixColumns.Select(column => column.Index));
        Assert.Equal([5, 4, 3, 2, 1], view.MatrixRows.Select(row => row.Cells.Count));
        Assert.All(view.MatrixRows, row => Assert.Equal(view.MatrixColumns.Take(row.Cells.Count), row.Cells.Select(cell => cell.Column)));
        Assert.Equal("Inspector.PhysicsManager.Matrix.0.5", view.MatrixRows[0].Cells[0].AutomationId);

        var known = PhysicsManagerAssetSerializer.Read(RepoFile.Read(Path.Combine("Tests", "Data", "PhysicsManager", "known.asset")));
        using var knownView = new PhysicsManagerInspectorViewModel(known, _undo);
        Assert.Equal(28, knownView.MatrixRows.Sum(row => row.Cells.Count));
        Assert.False(Cell(knownView, 8, 9).Collides);
    }

    [Fact]
    public void Undo_notifies_the_cells_and_a_new_name_rebuilds_the_matrix()
    {
        var document = new PhysicsManagerAssetDocument();
        using var view = new PhysicsManagerInspectorViewModel(document, _undo);
        var cell = Cell(view, 0, 4);
        cell.Collides = false;
        var cellNotified = Record(cell);

        _undo.Undo();

        Assert.Same(cell, Cell(view, 0, 4));
        Assert.Contains(nameof(cell.Collides), cellNotified);
        Assert.True(cell.Collides);

        var viewNotified = Record(view);
        _undo.Execute(PhysicsManagerAssetCommands.Set(document, "Name", s => s with { LayerNames = s.LayerNames.SetItem(8, "Player") }));

        Assert.Contains(nameof(view.MatrixRows), viewNotified);
        Assert.Contains(nameof(view.MatrixColumns), viewNotified);
        Assert.Equal(6, view.MatrixRows.Count);
        Assert.Equal(21, view.MatrixRows.Sum(row => row.Cells.Count));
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
            inputManagerOpener: path => InputManagerAssetSerializer.TryReadFile(_files.Full(path)),
            physicsManagerOpener: path => PhysicsManagerAssetSerializer.TryReadFile(_files.Full(path)));

        Assert.Contains(create.Items, item => item.Kind == AssetKind.PhysicsManager && item.Header == "Physics Manager");
        var created = create.Execute(AssetKind.PhysicsManager)!.Value;

        Assert.Equal("Assets/Settings/PhysicsManager.asset", created.Path);
        Assert.True(_files.Exists(created.Path + ".meta"));
        Assert.IsType<PhysicsManagerInspectorViewModel>(inspector.AssetView);
        Assert.Equal(created.Path, create.Execute(AssetKind.PhysicsManager)!.Value.Path);
        Assert.Single(Directory.GetFiles(_files.Full("Assets/Settings"), "*.asset"));

        selection.Clear();
        Assert.Null(inspector.AssetView);
    }
}
