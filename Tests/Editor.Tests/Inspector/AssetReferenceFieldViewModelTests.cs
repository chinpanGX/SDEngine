using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Project;
using Xunit;

namespace SDEngine.Editor.Tests;

// FR-INS-07 受け入れ条件 1（ドラッグ＆ドロップ。ViewModel テスト）。本物のマウスは使わず、ドロップの受け口（CanAccept、Drop）を呼ぶ。
public sealed class AssetReferenceFieldViewModelTests : IDisposable
{
    private const string Fields = """
        [{"name":"mesh","ftype":"ref","ref":{"kind":"asset","assetType":"Mesh"},"default":null,"meta":{}},
         {"name":"albedo","ftype":"ref","ref":{"kind":"asset","assetType":"Texture"},"default":null,"meta":{}}]
        """;

    private readonly ReferenceRig _rig = new(Fields);

    public void Dispose() => _rig.Dispose();

    private AssetReferenceFieldViewModel Field(string name) => _rig.Component.Field<AssetReferenceFieldViewModel>(name);

    [Fact]
    public void Dropping_a_matching_asset_stores_guid_and_file_id_and_undo_restores_none()
    {
        var mesh = Field("mesh");
        var pillar = _rig.Drag(ReferenceRig.ModelPath, "Hall_Pillar");

        Assert.True(mesh.IsNone);
        Assert.Equal("None (Mesh)", mesh.DisplayText);
        Assert.True(mesh.CanAccept(pillar));
        Assert.True(mesh.Drop(pillar));

        var stored = Assert.IsType<JsonObject>(_rig.Data.Get("mesh"));
        Assert.Equal(pillar.Guid.ToString(), stored["guid"]!.GetValue<string>());
        Assert.Equal(1, stored["fileID"]!.GetValue<long>());
        Assert.Equal("Hall_Pillar", mesh.DisplayText);
        Assert.Equal(1, _rig.Undo.UndoCount);

        _rig.Undo.Undo();
        Assert.Null(_rig.Data.Get("mesh"));
        Assert.True(mesh.IsNone);
        _rig.Undo.Redo();
        Assert.Equal("Hall_Pillar", mesh.DisplayText);
    }

    [Fact]
    public void A_non_matching_type_is_not_accepted_and_nothing_changes()
    {
        var mesh = Field("mesh");
        var texture = _rig.Drag(ReferenceRig.TexturePath);
        var model = _rig.Drag(ReferenceRig.ModelPath);   // モデル本体は Mesh ではない（Mesh はサブアセット）

        Assert.False(mesh.CanAccept(texture));
        Assert.False(mesh.Drop(texture));
        Assert.False(mesh.Drop(model));
        Assert.False(mesh.Drop(null));
        Assert.Null(_rig.Data.Get("mesh"));
        Assert.Equal(0, _rig.Undo.UndoCount);
    }

    [Fact]
    public void Texture_field_accepts_a_Texture2D_asset_the_way_the_search_alias_does()
    {
        var albedo = Field("albedo");
        var brick = _rig.Drag(ReferenceRig.TexturePath);

        Assert.Equal("Texture2D", brick.AssetType);
        Assert.True(albedo.Drop(brick));
        Assert.Equal("Brick", albedo.DisplayText);
        Assert.Equal(AssetDragData.MainAssetFileId, _rig.Data.Get("albedo")!["fileID"]!.GetValue<long>());
    }

    [Fact]
    public void Assigning_none_clears_the_reference_and_a_missing_target_is_shown_as_missing()
    {
        var mesh = Field("mesh");
        mesh.Drop(_rig.Drag(ReferenceRig.ModelPath, "Hall_Arch"));
        mesh.Assign(null);

        Assert.Null(_rig.Data.Get("mesh"));
        Assert.Equal(2, _rig.Undo.UndoCount);

        mesh.Assign(new AssetDragData(AssetGuid.NewId(), 1, "Mesh"));
        Assert.Equal("Missing (Mesh)", mesh.DisplayText);
        Assert.False(mesh.IsNone);
    }

    [Fact]
    public void Dropping_the_same_asset_again_does_not_add_an_undo_entry()
    {
        var mesh = Field("mesh");
        var pillar = _rig.Drag(ReferenceRig.ModelPath, "Hall_Pillar");
        mesh.Drop(pillar);
        mesh.Drop(pillar);

        Assert.Equal(1, _rig.Undo.UndoCount);
    }

    [Fact]
    public void Built_in_assets_are_named_and_the_drag_data_round_trips_through_its_string_form()
    {
        var mesh = Field("mesh");
        var cube = SDEngine.Editor.Core.Protocol.BuiltinAssets.Cube;
        mesh.Assign(new AssetDragData(AssetGuid.Parse(cube.Guid), cube.FileId, "Mesh"));
        Assert.Equal("Cube", mesh.DisplayText);

        var pillar = _rig.Drag(ReferenceRig.ModelPath, "Hall_Pillar");
        Assert.True(AssetDragData.TryParse(pillar.Serialize(), out var parsed));
        Assert.Equal(pillar, parsed);
        Assert.False(AssetDragData.TryParse("not json", out _));
        Assert.False(AssetDragData.TryParse("""{"guid":"zz","fileID":1,"type":"Mesh"}""", out _));
        Assert.False(AssetDragData.TryParse(null, out _));
    }

    [Fact]
    public void Drag_data_is_not_made_for_folders_unknown_files_or_assets_without_a_guid()
    {
        var folder = new AssetItemViewModel("Assets/Models", isFolder: true, _ => { });
        var text = new AssetItemViewModel("Assets/Notes/readme.txt", isFolder: false, _ => { });
        var unknown = new AssetItemViewModel("Assets/Nowhere/ghost.png", isFolder: false, _ => { });

        Assert.Null(AssetDragData.FromItem(folder, _rig.Database));
        Assert.Null(AssetDragData.FromItem(text, _rig.Database));   // 種類が決まらない
        Assert.Null(AssetDragData.FromItem(unknown, _rig.Database));
    }

    [Fact]
    public void Without_a_catalog_the_field_still_shows_the_guid_and_accepts_drops()
    {
        var component = SDEngine.Editor.Core.Inspector.InspectorViewModelBuilder.Build(
            SchemaFixtures.Component(Fields), SchemaFixtures.EmptyData);
        var mesh = component.Field<AssetReferenceFieldViewModel>("mesh");
        var drag = _rig.Drag(ReferenceRig.ModelPath, "Hall_Pillar");

        Assert.True(mesh.Drop(drag));
        Assert.Equal(drag.Guid.ToString(), mesh.DisplayText);
        Assert.Equal(["None"], mesh.CreatePicker().Items.Select(item => item.Name));
    }
}
