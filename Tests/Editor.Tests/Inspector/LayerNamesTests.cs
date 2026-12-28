using System.ComponentModel;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Inspector.PhysicsManager;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests;

// レイヤーの名前: 物理の設定のアセットの名前が、ヘッダの Layer、LayerMask の欄、当たるレイヤーの組の表に、同じ一覧で出る。
public sealed class LayerNamesTests : IDisposable
{
    private const string AssetPath = "Assets/Settings/PhysicsManager.asset";

    private static readonly LayerOption[] s_builtin =
        [new(0, "Default"), new(1, "TransparentFX"), new(2, "Ignore Raycast"), new(4, "Water"), new(5, "UI")];

    private readonly AssetProject _files = new();
    private readonly UndoStack _undo = new();
    private readonly SchemaDocument _schema = SampleScenes.LoadSchema();
    private readonly SceneDocument _scene = new();
    private readonly SelectionService _selection = new();
    private readonly AssetSelectionService _assetSelection = new();
    private readonly OpenAssetDocuments _documents = new(new DirtyAssetTracker(), new FakeRuntimeChannel(), null, null);
    private readonly LayerNames _names;
    private readonly EntityData _entity;
    private InspectorViewModel? _inspector;

    public LayerNamesTests()
    {
        _names = new LayerNames(() => File.Exists(_files.Full(AssetPath)) ? _documents.OpenPhysicsManager(_files.Full(AssetPath)) : null);
        _entity = _scene.CreateEntity("Camera");
        _scene.AddComponent(_entity.Id, ComponentData.CreateDefault(_schema, "Camera"));
    }

    public void Dispose()
    {
        _inspector?.Dispose();
        _files.Dispose();
    }

    private PhysicsManagerAssetDocument Document => _documents.OpenPhysicsManager(_files.Full(AssetPath))!;

    private EntityHeaderViewModel Header => _inspector!.Header!;

    private LayerMaskFieldViewModel Mask =>
        _inspector!.Components.Single(component => component.TypeName == "Camera").Field<LayerMaskFieldViewModel>("volumeMask");

    private void WriteAsset(PhysicsManagerSettings? settings = null)
    {
        _files.MakeFolder("Assets/Settings");
        new PhysicsManagerAssetDocument(_files.Full(AssetPath), settings).Save();
    }

    private InspectorViewModel OpenInspector(PhysicsManagerSettings? settings = null)
    {
        WriteAsset(settings);
        _names.Refresh();
        _inspector = new InspectorViewModel(
            _scene, _selection, _undo, _schema, assetSelection: _assetSelection,
            physicsManagerOpener: path => _documents.OpenPhysicsManager(_files.Full(path)), layerNames: _names);
        return _inspector;
    }

    private PhysicsManagerInspectorViewModel SelectAsset()
    {
        _assetSelection.Select(AssetPath);
        return Assert.IsType<PhysicsManagerInspectorViewModel>(_inspector!.AssetView);
    }

    private void SelectEntity()
    {
        _selection.Set([_entity.Id], _entity.Id);
    }

    private long MaskValue()
    {
        return long.Parse(
            _scene.Find(_entity.Id)!.FindComponent("Camera")!.Get("volumeMask")!.ToJsonString(), System.Globalization.CultureInfo.InvariantCulture);
    }

    private static List<string?> Record(INotifyPropertyChanged source)
    {
        var names = new List<string?>();
        source.PropertyChanged += (_, e) => names.Add(e.PropertyName);
        return names;
    }

    [Fact]
    public void Without_the_asset_the_list_is_the_five_builtin_layers()
    {
        _names.Refresh();

        Assert.Equal(s_builtin, _names.Named);
        Assert.Equal(s_builtin, LayerNames.Default.Named);
    }

    [Fact]
    public void A_new_name_appears_in_the_header_the_mask_and_the_matrix()
    {
        OpenInspector();
        SelectAsset().LayerNameItems[6].Name = "Player";

        LayerOption[] expected = [.. s_builtin, new(6, "Player")];
        var view = SelectAsset();
        Assert.Equal(expected, view.MatrixRows.Select(row => row.Layer));
        Assert.Equal(new LayerOption(6, "Player"), view.MatrixColumns[0]);
        Assert.Equal(21, view.MatrixRows.Sum(row => row.Cells.Count));
        SelectEntity();
        Assert.Equal(expected, Header.LayerChoices);
        Assert.Equal(expected, Mask.Layers.Select(layer => new LayerOption(layer.Index, layer.Name)));

        _undo.Undo();

        Assert.Equal(s_builtin, Header.LayerChoices);
        Assert.Equal(s_builtin, Mask.Layers.Select(layer => new LayerOption(layer.Index, layer.Name)));
        Assert.Equal(s_builtin, SelectAsset().MatrixRows.Select(row => row.Layer));
    }

    [Fact]
    public void The_new_layer_can_be_chosen()
    {
        OpenInspector();
        SelectAsset().LayerNameItems[6].Name = "Player";
        SelectEntity();

        Header.Layer = Header.LayerChoices.Single(layer => layer.Name == "Player");
        Mask.Layers.Single(layer => layer.Name == "Player").IsChecked = false;

        Assert.Equal(6, _scene.GetEntityInfo(_entity).Layer);
        Assert.Equal(0xFFFFFFBF, MaskValue());

        _undo.Undo();
        _undo.Undo();
        _undo.Undo();
        Assert.False(_undo.CanUndo);
        Assert.Equal(0, _scene.GetEntityInfo(_entity).Layer);
        Assert.Equal(0xFFFFFFFF, MaskValue());
        Assert.Equal(s_builtin, _names.Named);
    }

    [Fact]
    public void Changing_a_name_while_the_entity_is_shown_rebuilds_the_header()
    {
        OpenInspector();
        SelectEntity();
        Assert.Equal(5, Header.LayerChoices.Count);

        _undo.Execute(PhysicsManagerAssetCommands.Set(Document, "Name", settings => settings.WithLayerName(6, "Player")));

        Assert.Equal(6, Header.LayerChoices.Count);
    }

    [Fact]
    public void Builtin_layers_cannot_be_renamed()
    {
        OpenInspector();
        var items = SelectAsset().LayerNameItems;
        Assert.Equal(Enumerable.Range(0, 32), items.Select(item => item.Index));
        Assert.Equal([0, 1, 2, 4, 5], items.Where(item => item.IsReadOnly).Select(item => item.Index));

        foreach (var layer in s_builtin)
        {
            items[layer.Index].Name = "X";
            Assert.Equal(layer.Name, items[layer.Index].Name);
            Assert.Same(Document.Settings, Document.Settings.WithLayerName(layer.Index, "X"));
        }
        Assert.Equal(PhysicsManagerSettings.Default, Document.Settings);
        Assert.False(_undo.CanUndo);

        items[3].Name = "X";
        Assert.Equal("X", items[3].Name);
        Assert.Equal("X", Document.Settings.LayerNames[3]);
    }

    [Fact]
    public void Builtin_names_in_the_file_are_ignored()
    {
        var defaults = PhysicsManagerSettings.Default;
        OpenInspector(defaults with { LayerNames = defaults.LayerNames.SetItem(0, "Foo").SetItem(4, "") });

        Assert.Equal(s_builtin, _names.Named);
        var view = SelectAsset();
        Assert.Equal(s_builtin, view.MatrixRows.Select(row => row.Layer));
        Assert.Equal("Default", view.LayerNameItems[0].Name);

        Document.Save();
        var saved = PhysicsManagerAssetSerializer.ReadFile(_files.Full(AssetPath)).Settings.LayerNames;
        Assert.Equal("Foo", saved[0]);
        Assert.Equal("", saved[4]);
    }

    [Fact]
    public void Clearing_a_used_name_shows_the_number_and_keeps_the_value()
    {
        OpenInspector();
        SelectAsset().LayerNameItems[6].Name = "Player";
        SelectAsset().MatrixRows[0].Cells.Single(cell => cell.Column.Index == 6).Collides = false;
        _scene.SetField(_entity, EntityInfoView.TypeName, "layer", JsonValue.Create(6));
        _scene.SetField(_entity, "Camera", "volumeMask", JsonValue.Create(0x40L));
        SelectEntity();
        Assert.Equal(new LayerOption(6, "Player"), Header.Layer);
        Assert.Equal("", Header.UnnamedLayerText);
        var before = new SceneSerializer(_schema).Serialize(_scene);

        SelectAsset().LayerNameItems[6].Name = "";
        SelectEntity();

        Assert.Equal(new LayerOption(6, "Layer 6"), Header.Layer);
        Assert.Equal("Layer 6", Header.UnnamedLayerText);
        Assert.DoesNotContain(Header.LayerChoices, layer => layer.Index == 6);
        Assert.Equal(6, _scene.GetEntityInfo(_entity).Layer);
        Assert.Equal(0x40, MaskValue());
        Assert.False(Document.Settings.CanLayersCollide(6, 0));
        Assert.Equal(before, new SceneSerializer(_schema).Serialize(_scene));
    }

    [Fact]
    public void Spaces_around_a_name_are_removed()
    {
        OpenInspector();
        var items = SelectAsset().LayerNameItems;

        items[6].Name = " Player ";
        items[7].Name = "   ";

        Assert.Equal("Player", Document.Settings.LayerNames[6]);
        Assert.Equal([.. s_builtin, new(6, "Player")], _names.Named);
    }

    [Fact]
    public void Name_items_notify_on_undo_and_when_the_trimmed_name_is_unchanged()
    {
        OpenInspector();
        var view = SelectAsset();
        var item = view.LayerNameItems[6];
        item.Name = "Player";
        var notified = Record(item);

        item.Name = " Player ";
        Assert.Contains(nameof(item.Name), notified);
        Assert.Equal("Player", item.Name);

        notified.Clear();
        _undo.Undo();
        Assert.False(_undo.CanUndo);
        Assert.Contains(nameof(item.Name), notified);
        Assert.Same(item, view.LayerNameItems[6]);
        Assert.Equal("", item.Name);
    }

    [Fact]
    public void Refresh_follows_creating_and_deleting_the_asset()
    {
        var changes = 0;
        _names.Changed += (_, _) => changes++;
        _names.Refresh();
        Assert.Equal(s_builtin, _names.Named);

        WriteAsset(PhysicsManagerSettings.Default.WithLayerName(6, "Player"));
        _names.Refresh();
        Assert.Equal([.. s_builtin, new(6, "Player")], _names.Named);

        File.Delete(_files.Full(AssetPath));
        _documents.Close(_files.Full(AssetPath));
        _names.Refresh();
        Assert.Equal(s_builtin, _names.Named);

        _names.Refresh();
        Assert.Equal(2, changes);
    }

    [Fact]
    public void Setting_a_null_layer_does_nothing()
    {
        OpenInspector();
        SelectEntity();

        Header.Layer = null!;

        Assert.Equal(0, _scene.GetEntityInfo(_entity).Layer);
        Assert.False(_undo.CanUndo);
    }
}
