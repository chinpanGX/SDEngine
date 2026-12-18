using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.InputManager;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests;

// 入力の設定のアセット: Inspector で軸の値を変えて保存するとファイルの値が変わり、Undo で戻る。軸の追加と削除ができる。
// Project の Create で Assets/Settings/InputManager.asset と .meta ができ、選ぶと Inspector に出る
public sealed class InputManagerInspectorTests : IDisposable
{
    private readonly AssetProject _files = new();
    private readonly UndoStack _undo = new();

    public void Dispose()
    {
        _files.Dispose();
    }

    private (InputManagerInspectorViewModel View, InputManagerAssetDocument Document, string Path) Create()
    {
        var path = _files.Full("Assets/Settings/" + InputManagerAssetSerializer.FileName);
        var document = new InputManagerAssetDocument(path);
        document.Save();
        return (new InputManagerInspectorViewModel(document, _undo), document, path);
    }

    [Fact]
    public void Lists_the_axis_count_and_each_axis()
    {
        var (view, _, _) = Create();

        Assert.Equal(18, view.Size);
        Assert.Equal(18, view.Axes.Count);
        Assert.Equal("Horizontal", view.Axes[0].Name);
        Assert.Equal("right", view.Axes[0].PositiveButton);
        Assert.Equal(2, view.Axes[9].Type);
        Assert.Equal("Inspector.InputManager.Axis.9", view.Axes[9].AutomationId);
    }

    [Fact]
    public void Changing_a_value_and_saving_changes_the_file_and_undo_restores_it()   // 条件 3
    {
        var (view, document, path) = Create();

        view.Axes[0].Sensitivity = 5f;
        view.Axes[0].PositiveButton = "right shift";
        Assert.True(document.IsDirty);
        Assert.EndsWith("*", view.Title, StringComparison.Ordinal);
        document.Save();

        var saved = InputManagerAssetSerializer.ReadFile(path).Axes[0];
        Assert.Equal(5f, saved.Sensitivity);
        Assert.Equal("right shift", saved.PositiveButton);

        _undo.Undo();
        Assert.Equal("right", view.Axes[0].PositiveButton);
        _undo.Undo();
        Assert.Equal(3f, view.Axes[0].Sensitivity);
        Assert.Equal(InputAxisOptions.DefaultAxes, document.Axes);
        document.Save();
        Assert.Equal(InputAxisOptions.DefaultAxes, InputManagerAssetSerializer.ReadFile(path).Axes);
    }

    [Fact]
    public void Axes_can_be_added_and_removed_with_undo()   // 条件 3
    {
        var (view, document, path) = Create();

        view.AddCommand.Execute(null);
        Assert.Equal(19, view.Size);
        Assert.Equal(document.Axes[17], document.Axes[18]);

        view.Axes[0].RemoveCommand.Execute(null);
        Assert.Equal(18, view.Axes.Count);
        Assert.Equal("Vertical", view.Axes[0].Name);
        document.Save();
        Assert.Equal(18, InputManagerAssetSerializer.ReadFile(path).Axes.Count);
        Assert.Equal("Vertical", InputManagerAssetSerializer.ReadFile(path).Axes[0].Name);

        _undo.Undo();
        Assert.Equal("Horizontal", view.Axes[0].Name);
        Assert.Equal(19, view.Size);
        _undo.Undo();
        Assert.Equal(InputAxisOptions.DefaultAxes, document.Axes);
        Assert.True(document.IsDirty);
    }

    [Fact]
    public void Create_menu_writes_the_settings_asset_and_shows_it_in_the_inspector()
    {
        _files.MakeFolder("Assets/Profiles");
        _files.Database.Refresh();
        var project = new ProjectViewModel(new PhysicalAssetFileSystem(_files.Root), ProjectViewModel.DefaultRoot, _files.Database, _files.Logs);
        project.NavigateCommand.Execute("Assets/Profiles");
        var selection = new AssetSelectionService();
        var create = new CreateAssetViewModel(new AssetFactory(_files.Database, SampleScenes.LoadSchema()), project, selection);
        using var inspector = new InspectorViewModel(
            new SceneDocument(), new SelectionService(), _undo, SampleScenes.LoadSchema(), assetSelection: selection,
            inputManagerOpener: path => InputManagerAssetSerializer.TryReadFile(_files.Full(path)));

        Assert.Contains(create.Items, item => item.Kind == AssetKind.InputManager && item.Header == "Input Manager");
        var created = create.Execute(AssetKind.InputManager)!.Value;

        Assert.Equal("Assets/Settings/InputManager.asset", created.Path);
        Assert.True(_files.Exists(created.Path + ".meta"));
        Assert.Equal(InputAxisOptions.DefaultAxes, InputManagerAssetSerializer.ReadFile(_files.Full(created.Path)).Axes);
        Assert.IsType<InputManagerInspectorViewModel>(inspector.AssetView);

        // 2 回目は、上書きも番号付きの別ファイルも作らず、同じファイルを返す。
        Assert.Equal(created.Path, create.Execute(AssetKind.InputManager)!.Value.Path);
        Assert.False(_files.Exists("Assets/Settings/InputManager 1.asset"));
        Assert.False(_undo.CanUndo);
    }
}
