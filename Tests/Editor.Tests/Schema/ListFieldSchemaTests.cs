using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Schema;
using Xunit;

namespace SDEngine.Editor.Tests;

// 並びのフィールド（ftype が list）の最小の形（FR-INS-05。D-PH-17、D-EDT-27）。
public class ListFieldSchemaTests
{
    private const string Guid2 = "22222222222222222222222222222222";

    [Fact]
    public void MeshRenderer_materials_is_a_list_of_Material_references()
    {
        var schema = SampleScenes.LoadSchema();
        var field = schema.FindComponent("MeshRenderer")!.FindField("materials")!;

        Assert.Equal("list", field.FieldType);
        Assert.NotNull(field.Element);
        Assert.Equal("ref", field.Element!.FieldType);
        Assert.Equal(ReferenceKind.Asset, field.Element.Reference!.Kind);
        Assert.Equal("Material", field.Element.Reference.AssetType);
        Assert.Empty(field.DefaultValue!.AsArray());
    }

    [Fact]
    public void A_field_that_is_not_a_list_has_no_element()
    {
        var schema = SampleScenes.LoadSchema();

        Assert.Null(schema.FindComponent("MeshFilter")!.FindField("mesh")!.Element);
        Assert.Null(schema.FindComponent("Light")!.FindField("intensity")!.Element);
    }

    [Fact]
    public void Camera_volumeMask_is_a_layerMask_and_MeshFilter_mesh_is_a_Mesh_reference()
    {
        var schema = SampleScenes.LoadSchema();

        Assert.Equal("layerMask", schema.FindComponent("Camera")!.FindField("volumeMask")!.FieldType);
        var mesh = schema.FindComponent("MeshFilter")!.FindField("mesh")!;
        Assert.Equal("ref", mesh.FieldType);
        Assert.Equal("Mesh", mesh.Reference!.AssetType);
        Assert.Equal("Clipping Planes", schema.FindComponent("Camera")!.FindField("nearClipPlane")!.Meta.Header);
    }

    [Fact]
    public void A_list_value_is_validated_as_an_array_of_elements()
    {
        var schema = SampleScenes.LoadSchema();
        var renderer = ComponentData.CreateDefault(schema, "MeshRenderer");
        Assert.Empty(renderer.Validate(schema));

        renderer.Set("materials", new JsonArray(
            new JsonObject { ["guid"] = Guid2, ["fileID"] = 2100000 }, null));
        Assert.Empty(renderer.Validate(schema));

        renderer.Set("materials", JsonValue.Create(5));
        Assert.Single(renderer.Validate(schema));

        renderer.Set("materials", new JsonArray(JsonValue.Create(5)));
        Assert.Single(renderer.Validate(schema));
    }

    [Fact]
    public void A_layerMask_value_must_be_an_integer()
    {
        var schema = SampleScenes.LoadSchema();
        var camera = ComponentData.CreateDefault(schema, "Camera");
        Assert.Empty(camera.Validate(schema));

        camera.Set("volumeMask", JsonValue.Create(5L));
        Assert.Empty(camera.Validate(schema));

        camera.Set("volumeMask", JsonValue.Create("all"));
        Assert.Single(camera.Validate(schema));
    }

    [Fact]
    public void A_list_whose_schema_has_no_element_still_parses_with_a_null_element()
    {
        var json = """
            {
              "schemaHash": "x", "enums": [],
              "components": [ { "category": "Test", "classId": 114, "formerNames": [], "serializedVersion": 1, "type": "T",
                "fields": [ { "default": [], "ftype": "list", "meta": {}, "name": "items" } ] } ]
            }
            """;

        var schema = SchemaDocument.Parse(json);

        Assert.Null(schema.FindComponent("T")!.FindField("items")!.Element);
    }
}
