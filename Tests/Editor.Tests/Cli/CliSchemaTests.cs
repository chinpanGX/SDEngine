using System.Text.Json.Nodes;
using SDEngine.Editor.Cli;
using SDEngine.Editor.Core.Schema;
using Xunit;

namespace SDEngine.Editor.Tests.Cli;

// schema（型とフィールドの問い合わせ）。期待値は、テストの中で Parse した schema.json から作る。
public sealed class CliSchemaTests
{
    private static readonly SchemaDocument s_schema = SchemaDocument.Parse(RepoFile.Read("Editor/Editor.Core/Protocol/schema.json"));

    // Assets/ の無いフォルダを --project に渡し、プロジェクトのファイルを読まずに動くことも確かめる。
    private static CliResult Run(params string[] args)
    {
        using var output = new StringWriter();
        using var error = new StringWriter();
        var code = CliApp.Run([.. args, "--project", Path.GetTempPath()], output, error);
        return new CliResult(code, output.ToString(), error.ToString());
    }

    private static JsonObject RunJson(params string[] args)
    {
        var result = Run(args);
        Assert.True(result.ExitCode == 0, result.Error);
        return JsonNode.Parse(result.Output)!.AsObject();
    }

    private static List<(string Type, List<(string Name, string Type)> Fields)> Shape(JsonArray types, string fieldsKey)
    {
        return [.. types.Select(type => (
            type!["type"]!.GetValue<string>(),
            type[fieldsKey]!.AsArray().Select(field => (field!["name"]!.GetValue<string>(), field["type"]!.GetValue<string>())).ToList()))];
    }

    private static List<(string Type, List<(string Name, string Type)> Fields)> Shape(IEnumerable<ComponentSchema> types)
    {
        return [.. types.Select(type => (type.TypeName, type.Fields.Select(field => (field.Name, field.FieldType)).ToList()))];
    }

    private static IEnumerable<(ComponentSchema Type, FieldSchema Field, JsonObject Json)> AllFields(JsonObject json)
    {
        foreach (var (key, fieldsKey, types) in new[]
        {
            ("components", "fields", s_schema.Components),
            ("volumeOverrides", "parameters", s_schema.VolumeOverrides),
        })
        {
            var array = json[key]!.AsArray();
            for (var i = 0; i < types.Count; ++i)
            {
                var fields = array[i]![fieldsKey]!.AsArray();
                for (var j = 0; j < types[i].Fields.Count; ++j)
                {
                    yield return (types[i], types[i].Fields[j], fields[j]!.AsObject());
                }
            }
        }
    }

    [Fact]
    public void TypesAndFieldsMatchSchemaDocument()
    {
        var json = RunJson("schema");

        Assert.Equal(Shape(s_schema.Components), Shape(json["components"]!.AsArray(), "fields"), new ShapeComparer());
        Assert.Equal(Shape(s_schema.VolumeOverrides), Shape(json["volumeOverrides"]!.AsArray(), "parameters"), new ShapeComparer());
        var enums = json["enums"]!.AsArray();
        Assert.Equal(s_schema.Enums.Select(e => e.Name), enums.Select(e => e!["name"]!.GetValue<string>()));
        Assert.Equal(
            s_schema.Enums.SelectMany(e => e.Values.Select(v => (v.Name, v.Value))),
            enums.SelectMany(e => e!["values"]!.AsArray().Select(v => (v!["name"]!.GetValue<string>(), v["value"]!.GetValue<int>()))));
    }

    [Fact]
    public void RangeEnumAndReferenceMatchSchema()
    {
        var json = RunJson("schema");
        int ranges = 0, enums = 0, references = 0;
        foreach (var (type, field, fieldJson) in AllFields(json))
        {
            var label = $"{type.TypeName}.{field.Name}";
            var meta = field.Meta;
            if (meta.Range is var (min, max))
            {
                ++ranges;
                Assert.Equal(min, fieldJson["range"]!["min"]!.GetValue<float>());
                Assert.Equal(max, fieldJson["range"]!["max"]!.GetValue<float>());
            }
            else if (meta.Min is not null || meta.Max is not null)
            {
                Assert.Equal(meta.Min, fieldJson["range"]!["min"]?.GetValue<float>());
                Assert.Equal(meta.Max, fieldJson["range"]!["max"]?.GetValue<float>());
            }
            else
            {
                Assert.True(fieldJson["range"] is null, label);
            }

            if (field.EnumName is { } enumName)
            {
                ++enums;
                Assert.Equal(
                    s_schema.FindEnum(enumName)!.Values.Select(v => v.Name),
                    fieldJson["enum"]!.AsArray().Select(v => v!.GetValue<string>()));
            }
            else
            {
                Assert.True(fieldJson["enum"] is null, label);
            }

            if (field.Reference is { } reference)
            {
                ++references;
                var referenceJson = fieldJson["reference"]!;
                Assert.Equal(reference.Kind.ToString().ToLowerInvariant(), referenceJson["kind"]!.GetValue<string>());
                Assert.Equal(reference.AssetType, referenceJson["assetType"]!.GetValue<string>());
                Assert.Equal(reference.RequiredComponents, referenceJson["requiredComponents"]!.AsArray().Select(c => c!.GetValue<string>()));
            }
            else
            {
                Assert.True(fieldJson["reference"] is null, label);
            }
        }
        // 範囲、列挙、参照のフィールドがスキーマにあり、比べたことを確かめる。
        Assert.True(ranges > 0);
        Assert.True(enums > 0);
        Assert.True(references > 0);
    }

    [Fact]
    public void SingleTypeAndUnknownTypeReturnsOne()
    {
        var json = RunJson("schema", "Transform");
        var components = json["components"]!.AsArray();
        Assert.Equal("Transform", Assert.Single(components)!["type"]!.GetValue<string>());
        Assert.Empty(json["volumeOverrides"]!.AsArray());
        Assert.Equal(Shape([s_schema.FindComponent("Transform")!]), Shape(components, "fields"), new ShapeComparer());

        var bloom = RunJson("schema", "Bloom");
        Assert.Empty(bloom["components"]!.AsArray());
        Assert.Equal("Bloom", Assert.Single(bloom["volumeOverrides"]!.AsArray())!["type"]!.GetValue<string>());

        var unknown = Run("schema", "NoSuchType");
        Assert.Equal(1, unknown.ExitCode);
        Assert.NotEmpty(unknown.Error);
    }

    // タプルの中の List を要素で比べる。
    private sealed class ShapeComparer : IEqualityComparer<(string Type, List<(string Name, string Type)> Fields)>
    {
        public bool Equals((string Type, List<(string Name, string Type)> Fields) x, (string Type, List<(string Name, string Type)> Fields) y)
        {
            return x.Type == y.Type && x.Fields.SequenceEqual(y.Fields);
        }

        public int GetHashCode((string Type, List<(string Name, string Type)> Fields) obj) => obj.Type.GetHashCode(StringComparison.Ordinal);
    }
}
