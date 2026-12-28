using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Schema;
using Xunit;

namespace SDEngine.Editor.Tests;

public class SchemaDocumentTests
{
    [Fact]
    public void Parse_ReadsComponentsFieldsMetaAndEnums()
    {
        var schema = SchemaDocument.Parse(RepoFile.ReadTestData("schema_inspector_sample.json"));

        Assert.Equal("0000000000000000", schema.SchemaHash);
        var light = schema.FindComponent("SampleLight");
        Assert.NotNull(light);
        Assert.Equal("Sample", light.Category);
        Assert.Equal(114, light.ClassId);
        Assert.Equal(1, light.SerializedVersion);

        var spotAngle = light.FindField("spotAngle");
        Assert.NotNull(spotAngle);
        Assert.Equal("float", spotAngle.FieldType);
        Assert.Equal(1.0f, spotAngle.Meta.Range!.Value.Min);
        Assert.Equal(179.0f, spotAngle.Meta.Range!.Value.Max);
        Assert.Equal("deg", spotAngle.Meta.Unit);
        Assert.NotNull(spotAngle.VisibleIf);
        Assert.Equal(FieldConditionOperator.Equal, spotAngle.VisibleIf.Operator);
        Assert.Equal("type", spotAngle.VisibleIf.Field);

        Assert.Equal("SampleLightType", light.FindField("type")!.EnumName);
        Assert.Equal(0.1f, light.FindField("shadowStrength")!.Meta.Step);
        Assert.Equal("Cookie texture", light.FindField("cookie")!.Meta.Tooltip);

        var volume = schema.FindComponent("SampleVolume");
        Assert.Equal(new[] { "OldSampleVolume" }, volume!.FormerNames);
        Assert.True(volume.FindField("tint")!.Meta.Hdr);

        var enumSchema = schema.FindEnum("SampleLightType");
        Assert.NotNull(enumSchema);
        Assert.Equal(new[] { "Directional", "Spot" }, enumSchema.Values.Select(value => value.Name));
        Assert.Null(schema.FindComponent("NoSuchComponent"));
    }

    [Fact]
    public void Structs_are_read_and_merged()
    {
        static string Document(string structs) => $$"""
            {
              "schemaHash": "0000000000000000", "enums": [],
              "components": [ { "category": "Test", "classId": 114, "type": "Holder", "fields": [
                { "default": {}, "ftype": "struct", "meta": {}, "name": "inner", "struct": "A" },
                { "default": 0, "ftype": "int", "meta": {}, "name": "plain" } ] } ],
              "structs": [ {{structs}} ]
            }
            """;
        const string X = """{ "default": 0, "ftype": "int", "meta": {}, "name": "x" }""";
        const string Y = """{ "default": 0, "ftype": "int", "meta": {}, "name": "y" }""";
        var builtin = SchemaDocument.Parse(Document($$"""{ "name": "A", "fields": [ {{X}} ] }"""));
        var project = SchemaDocument.Parse(Document($$"""{ "name": "A", "fields": [ {{Y}} ] }, { "name": "B", "fields": [ {{Y}}, {{X}} ] }"""));

        var fields = builtin.FindComponent("Holder")!.Fields;
        Assert.Equal("A", fields[0].StructName);
        Assert.Null(fields[1].StructName);

        // 名前が重なったら、組み込みの定義を残す。無いものだけを足す。
        var merged = builtin.MergedWith(project);
        Assert.Equal(["A", "B"], merged.Structs.Select(info => info.Name));
        Assert.Equal(["x"], merged.FindStruct("A")!.Fields.Select(field => field.Name));
        Assert.Equal(["y", "x"], merged.FindStruct("B")!.Fields.Select(field => field.Name));
        Assert.Null(merged.FindStruct("C"));

        // structs の節が無い型情報は、空として読む。
        var none = SchemaDocument.Parse("""{ "schemaHash": "0000000000000000", "enums": [], "components": [] }""");
        Assert.Empty(none.Structs);
    }

    [Fact]
    public void Parse_ReadsTheSchemaHashThatIsWrittenInTheFile_WithoutComputingIt()
    {
        var json = RepoFile.ReadTestData("schema_inspector_sample.json").Replace("0000000000000000", "feedfacecafebeef");
        Assert.Equal("feedfacecafebeef", SchemaDocument.Parse(json).SchemaHash);
    }

    [Fact]
    public void Parse_ReadsTheCommittedSchema()
    {
        var text = RepoFile.Read("Editor/Editor.Core/Protocol/schema.json");
        var schema = SchemaDocument.Parse(text);
        Assert.Equal(16, schema.SchemaHash.Length);
        Assert.Equal(JsonNode.Parse(text)!["schemaHash"]!.GetValue<string>(), schema.SchemaHash);
    }

    [Fact]
    public void Parse_OfInvalidJson_Throws()
    {
        Assert.ThrowsAny<Exception>(() => SchemaDocument.Parse("{}"));
        Assert.ThrowsAny<Exception>(() => SchemaDocument.Parse("not json"));
    }

    [Fact]
    public void CreateDefault_FillsEveryFieldFromTheSchemaAndDoesNotShareNodes()
    {
        var schema = SchemaDocument.Parse(RepoFile.ReadTestData("schema_inspector_sample.json"));
        var first = ComponentData.CreateDefault(schema, "SampleVolume");
        var second = ComponentData.CreateDefault(schema, "SampleVolume");

        Assert.Equal("SampleVolume", first.TypeName);
        Assert.Equal(3, first.Values.Count);
        first.Get("intensity")!.AsObject()["value"] = 9.0;
        Assert.Equal(1.0, second.Get("intensity")!.AsObject()["value"]!.GetValue<double>());
        Assert.Throws<KeyNotFoundException>(() => ComponentData.CreateDefault(schema, "NoSuchComponent"));
    }

    [Fact]
    public void Parse_ReadsVolumeOverridesSeparatelyFromComponents()
    {
        const string json = """
            {
              "schemaHash": "0000000000000000",
              "components": [{"type": "Light", "category": "Rendering", "classId": 108, "fields": []}],
              "volumeOverrides": [
                {"type": "Bloom", "category": "Post-processing", "classId": 114, "serializedVersion": 1,
                 "formerNames": [],
                 "fields": [{"name": "intensity", "ftype": "float", "default": {"override": false, "value": 0.0}, "meta": {"min": 0.0}}]}
              ],
              "enums": [],
              "structs": []
            }
            """;
        var schema = SchemaDocument.Parse(json);

        var bloom = Assert.Single(schema.VolumeOverrides);
        Assert.Equal("Bloom", bloom.TypeName);
        Assert.Equal("Post-processing", bloom.Category);
        Assert.Same(bloom, schema.FindVolumeOverride("Bloom"));
        Assert.Null(schema.FindComponent("Bloom"));
        Assert.Null(schema.FindVolumeOverride("Light"));
        Assert.False(bloom.FindField("intensity")!.DefaultValue!["override"]!.GetValue<bool>());
        Assert.Single(schema.Components);
    }

    [Fact]
    public void Parse_TreatsMissingVolumeOverridesAsEmpty()
    {
        var schema = SchemaDocument.Parse("""{"schemaHash": "0000000000000000", "components": [], "enums": []}""");

        Assert.Empty(schema.VolumeOverrides);
        Assert.Null(schema.FindVolumeOverride("Bloom"));
    }
}
