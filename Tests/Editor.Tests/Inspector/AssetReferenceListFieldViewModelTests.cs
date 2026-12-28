using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Protocol;
using Xunit;

namespace SDEngine.Editor.Tests;

// アセット参照フィールドの並び。Unity の配列の見せ方: 要素の数、要素ごとの欄、「+」と「−」。並べ替えは作らない。
public sealed class AssetReferenceListFieldViewModelTests : IDisposable
{
    // Mesh Renderer の materials と同じ形（schema.json の型情報）
    private const string Fields = """
        [{"name":"materials","ftype":"list","default":[],"meta":{},"element":{"name":"","ftype":"ref","default":null,"meta":{},"ref":{"kind":"asset","assetType":"Material"}}}]
        """;

    private readonly ReferenceRig _rig = new(Fields, new JsonArray(), "materials");

    public void Dispose() => _rig.Dispose();

    private AssetReferenceListFieldViewModel List => _rig.Component.Field<AssetReferenceListFieldViewModel>("materials");

    private JsonArray Stored => _rig.Data.Get("materials")!.AsArray();

    [Fact]
    public void Mesh_Renderer_schema_makes_a_list_row_labelled_Materials_with_no_elements()
    {
        var real = InspectorViewModelBuilder.Build(
            SchemaFixtures.Components($$"""[{{ComponentJson("MeshRenderer", RealMaterialsField())}}]"""),
            new SDEngine.Editor.Core.Data.ComponentData("MeshRenderer"));

        var list = real.Field<AssetReferenceListFieldViewModel>("materials");
        Assert.Equal("Materials", list.Label);
        Assert.Equal(0, list.Count);
        Assert.Empty(list.Elements);
        Assert.Equal("Inspector.MeshRenderer.materials", list.AutomationId);
        Assert.Equal("Inspector.MeshRenderer.materials.Size", list.SizeAutomationId);
        Assert.Same(list, real.Rows.Single());
    }

    [Fact]
    public void Plus_adds_a_none_element_at_the_end_and_minus_removes_the_last_one()
    {
        Assert.False(List.RemoveCommand.CanExecute(null));   // 0 個のときは無効

        List.AddCommand.Execute(null);
        List.AddCommand.Execute(null);

        Assert.Equal(2, List.Count);
        Assert.Equal(["Element 0", "Element 1"], List.Elements.Select(element => element.Label));
        Assert.Equal(["None (Material)", "None (Material)"], List.Elements.Select(element => element.DisplayText));
        Assert.Equal(2, Stored.Count);
        Assert.True(List.RemoveCommand.CanExecute(null));
        Assert.Equal(2, _rig.Undo.UndoCount);   // 1 回の操作 = Undo 1 回

        List.RemoveCommand.Execute(null);
        Assert.Equal(1, List.Count);
        Assert.Single(List.Elements);
        _rig.Undo.Undo();
        Assert.Equal(2, List.Count);
        Assert.Equal(2, List.Elements.Count);
        _rig.Undo.Undo();
        _rig.Undo.Undo();
        Assert.Equal(0, List.Count);
        Assert.Empty(List.Elements);
        Assert.False(List.RemoveCommand.CanExecute(null));
    }

    [Fact]
    public void Setting_the_count_grows_at_the_end_with_none_and_shrinks_from_the_end_in_one_undo()
    {
        List.Count = 3;
        Assert.Equal(3, Stored.Count);
        Assert.All(Stored, item => Assert.Null(item));
        Assert.Equal(1, _rig.Undo.UndoCount);

        List.Elements[0].Assign(ReferenceRig.Material(2100000));
        List.Elements[2].Assign(ReferenceRig.Material(2100001));
        List.Count = 2;   // 末尾の 1 つが消える
        Assert.Equal(2, List.Elements.Count);
        Assert.Equal(2100000, Stored[0]!["fileID"]!.GetValue<long>());
        Assert.Null(Stored[1]);
        Assert.Equal(4, _rig.Undo.UndoCount);

        _rig.Undo.Undo();
        Assert.Equal(3, List.Count);
        Assert.Equal(2100001, Stored[2]!["fileID"]!.GetValue<long>());

        List.Count = -4;   // 負の数は 0 個
        Assert.Equal(0, List.Count);
        List.Count = 0;    // 同じ数は何もしない
        Assert.Equal(4, _rig.Undo.UndoCount);
    }

    [Fact]
    public void Elements_that_were_replaced_are_not_kept_alive_by_the_field()
    {
        List.Count = 2;
        var replaced = WeakElements();
        List.Count = 3;   // 要素を作り直す
        List.Count = 1;

        GC.Collect();
        GC.WaitForPendingFinalizers();
        GC.Collect();

        Assert.All(replaced, element => Assert.False(element.IsAlive));
        Assert.Single(List.Elements);
    }

    [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.NoInlining)]
    private WeakReference[] WeakElements()
    {
        return [.. List.Elements.Select(element => new WeakReference(element))];
    }

    [Fact]
    public void Dropping_a_material_on_an_element_assigns_it_and_one_undo_restores_the_whole_list()
    {
        List.Count = 2;
        var material = ReferenceRig.Material(2100000);

        Assert.True(List.Elements[1].CanAccept(material));
        Assert.True(List.Elements[1].Drop(material));

        Assert.Null(Stored[0]);
        Assert.Equal(material.Guid.ToString(), Stored[1]!["guid"]!.GetValue<string>());
        Assert.Equal(2100000, Stored[1]!["fileID"]!.GetValue<long>());
        Assert.Equal("Missing (Material)", List.Elements[1].DisplayText);   // 表に無い GUID
        Assert.Equal("None (Material)", List.Elements[0].DisplayText);
        Assert.Equal(2, _rig.Undo.UndoCount);

        _rig.Undo.Undo();
        Assert.Null(Stored[1]);
        Assert.Equal(2, List.Count);
        Assert.Equal("None (Material)", List.Elements[1].DisplayText);
    }

    [Fact]
    public void Only_materials_are_accepted_on_an_element()
    {
        List.Count = 1;
        var texture = _rig.Drag(ReferenceRig.TexturePath);
        var mesh = _rig.Drag(ReferenceRig.ModelPath, "Hall_Pillar");

        Assert.False(List.Elements[0].CanAccept(texture));
        Assert.False(List.Elements[0].Drop(texture));
        Assert.False(List.Elements[0].Drop(mesh));
        Assert.Null(Stored[0]);
        Assert.Equal(1, _rig.Undo.UndoCount);   // Count = 1 の 1 回だけ
    }

    [Fact]
    public void The_built_in_default_material_is_named_and_the_picker_lists_materials_including_sub_assets()
    {
        var material = BuiltinAssets.DefaultMaterial;
        _rig.Data.Set("materials", new JsonArray(material.ToJson()));
        using var rebuilt = InspectorViewModelBuilder.Build(
            _rig.Schema, _rig.Data, new ComponentEditContext(_rig.Scene, _rig.Owner.Id, _rig.Undo, null, _rig.Schema, null, _rig.Catalog));
        var element = rebuilt.Field<AssetReferenceListFieldViewModel>("materials").Elements.Single();

        Assert.Equal("Element 0", element.Label);
        Assert.Equal("Default Material", element.DisplayText);
        Assert.Equal("Inspector.FixtureComponent.materials.Element0", element.AutomationId);
        Assert.Equal(["None", "Default Material", "Default Particle Material", "Hall_Stone"], element.CreatePicker().Items.Select(item => item.Name));
    }

    [Fact]
    public void A_list_whose_elements_are_not_asset_references_gets_no_row_until_a_type_needs_it()
    {
        var component = InspectorViewModelBuilder.Build(SchemaFixtures.Component("""
            [{"name":"values","ftype":"list","default":[],"meta":{},"element":{"name":"","ftype":"float","default":0,"meta":{}}}]
            """), SchemaFixtures.EmptyData);

        Assert.Empty(component.Rows);
    }

    private static string ComponentJson(string type, string fieldJson)
    {
        return $$"""{"category":"Rendering","classId":114,"formerNames":[],"serializedVersion":1,"type":"{{type}}","fields":[{{fieldJson}}]}""";
    }

    // リポジトリの schema.json の MeshRenderer.materials そのもの（型情報）
    private static string RealMaterialsField()
    {
        var root = JsonNode.Parse(RepoFile.Read("Editor/Editor.Core/Protocol/schema.json"))!;
        var renderer = root["components"]!.AsArray().Single(component => component!["type"]!.GetValue<string>() == "MeshRenderer")!;
        return renderer["fields"]!.AsArray().Single(field => field!["name"]!.GetValue<string>() == "materials")!.ToJsonString();
    }
}
