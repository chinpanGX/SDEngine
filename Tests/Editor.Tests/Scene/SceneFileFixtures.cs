using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Tests.SceneFiles;

/// <summary>シーンの保存と読み込みのテストの道具。</summary>
internal static class SceneFileFixtures
{
    public static readonly EntityId ExtraId = EntityId.Parse("c0c0c0c0c0c0c0c0c0c0c0c0c0c0c001");

    /// <summary>
    /// 型情報にあるすべてのコンポーネントを、既定値と違う値で持つシーン。根が 3 つ（並び順を確かめる）、2 つ目の根の下に子が 3 つ、
    /// 最後の子の下に孫が 1 つ。アセットの参照（<c>{guid, fileID}</c>）とエンティティの参照も持つ。
    /// </summary>
    public static SceneDocument EveryComponent(SchemaDocument schema)
    {
        var scene = new SceneDocument();
        var others = schema.Components.Where(c => c.TypeName is not ("EntityInfo" or "Transform")).ToList();

        EntityId Id(int n) => EntityId.Parse("aa" + new string('b', 28) + n.ToString("x2"));

        scene.CreateEntity(Id(1), null, 0, [Info(schema, "Root A"), Transform(schema, 1)]);
        scene.CreateEntity(Id(2), null, 1, [Info(schema, "Root B"), Transform(schema, 2)]);
        scene.CreateEntity(Id(3), null, 2, [Info(schema, "Root C"), Transform(schema, 3)]);
        for (var index = 0; index < 3; index++)
        {
            var childId = Id(10 + index);
            var components = new List<ComponentData> { Info(schema, $"Child {index}"), Transform(schema, 10 + index) };
            // 子ごとに、コンポーネントを順番に割り当てる（全部の型が、どれかのエンティティに入る）。
            for (var at = index; at < others.Count; at += 3)
            {
                components.Add(Mutated(schema, others[at], Id(1)));
            }
            scene.CreateEntity(childId, Id(2), index, components);
        }
        scene.CreateEntity(Id(20), Id(12), 0, [Info(schema, "Grandchild \"quoted\": colon"), Transform(schema, 20)]);
        return scene;
    }

    public static ComponentData Info(SchemaDocument schema, string name)
    {
        var info = ComponentData.CreateDefault(schema, "EntityInfo");
        info.Set("name", JsonValue.Create(name));
        return info;
    }

    public static ComponentData Transform(SchemaDocument schema, int seed)
    {
        var transform = ComponentData.CreateDefault(schema, "Transform");
        transform.Set("localPosition", Floats(seed, seed + 0.5, -seed));
        transform.Set("localScale", Floats(1, 1 + seed, 1));
        return transform;
    }

    private static JsonArray Floats(params double[] values)
    {
        return new JsonArray([.. values.Select(value => (JsonNode?)JsonValue.Create(value))]);
    }

    /// <summary>コンポーネントの全フィールドを、既定値と違う値にする。</summary>
    public static ComponentData Mutated(SchemaDocument schema, ComponentSchema component, EntityId other)
    {
        var data = ComponentData.CreateDefault(schema, component.TypeName);
        foreach (var field in component.Fields)
        {
            data.Set(field.Name, NonDefault(schema, field, other));
        }
        return data;
    }

    private static JsonNode? NonDefault(SchemaDocument schema, FieldSchema field, EntityId other)
    {
        switch (field.FieldType)
        {
            case "bool":
                return JsonValue.Create(!(field.DefaultValue?.GetValue<bool>() ?? false));
            case "int":
                return JsonValue.Create(7);
            case "layerMask":
                return JsonValue.Create(5);
            case "float":
                return JsonValue.Create(1.25);
            case "vec2":
                return Floats(0.25, -0.5);
            case "vec3":
                return Floats(0.25, -0.5, 4);
            case "vec4" or "quat" or "color":
                return Floats(0.25, 0.5, 0.75, 1);
            case "string":
                return JsonValue.Create("text, with: \"quote\"");
            case "enum":
                return JsonValue.Create(schema.FindEnum(field.EnumName!)!.Values[^1].Name);
            case "list":
                return new JsonArray(NonDefault(schema, field.Element!, other));
            case "ref":
                return field.Reference!.Kind == ReferenceKind.Entity
                    ? new JsonObject { ["entity"] = other.ToString() }
                    : new JsonObject { ["guid"] = "0123456789abcdef0123456789abcd01", ["fileID"] = 4300000 };
            case "curve":
                return SampleScenes.CurveJson(2, 4, (0, 0.25, 0, 1));
            case "gradient":
                return SampleScenes.GradientJson(
                    SDEngine.Editor.Core.Assets.GradientMode.Fixed, [(0, 0.25, 0.5, 0.75), (1, 1, 0, 0)], [(1, 0.5)]);
            case "struct":
                return new JsonObject(schema.FindStruct(field.StructName!)!.Fields
                    .Select(member => KeyValuePair.Create(member.Name, NonDefault(schema, member, other))));
            default:
                throw new NotSupportedException(field.FieldType);
        }
    }

    /// <summary>エンティティの並び（親、子の並び、コンポーネントの型ごとの値）が同じか。コンポーネントの並びは比べない（ファイルでは決まった順に並ぶ）。</summary>
    public static void AssertSameData(SceneDocument expected, SceneDocument actual)
    {
        Xunit.Assert.Equal(expected.Roots, actual.Roots);
        Xunit.Assert.Equal(expected.EntityCount, actual.EntityCount);
        foreach (var entity in expected.Entities())
        {
            var other = actual.Find(entity.Id) ?? throw new Xunit.Sdk.XunitException($"読み込み後に無い: {entity.Id}");
            Xunit.Assert.Equal(entity.Parent, other.Parent);
            Xunit.Assert.Equal(entity.Children, other.Children);
            Xunit.Assert.Equal(
                entity.Components.Select(c => c.TypeName).Order(StringComparer.Ordinal),
                other.Components.Select(c => c.TypeName).Order(StringComparer.Ordinal));
            foreach (var component in entity.Components)
            {
                var read = other.FindComponent(component.TypeName)!;
                foreach (var (name, value) in component.Values)
                {
                    Xunit.Assert.True(
                        SameValue(value, read.Get(name)),
                        $"{entity.Id} {component.TypeName}.{name}: {value?.ToJsonString()} != {read.Get(name)?.ToJsonString()}");
                }
            }
        }
    }

    // 数は、持っている型（double、float、long）によらず、数として比べる。
    private static bool SameValue(JsonNode? left, JsonNode? right)
    {
        switch (left)
        {
            case null:
                return right is null;
            case JsonArray leftArray:
                return right is JsonArray rightArray && leftArray.Count == rightArray.Count
                    && leftArray.Zip(rightArray).All(pair => SameValue(pair.First, pair.Second));
            case JsonObject leftObject:
                return right is JsonObject rightObject && leftObject.Count == rightObject.Count
                    && leftObject.All(pair => rightObject.ContainsKey(pair.Key) && SameValue(pair.Value, rightObject[pair.Key]));
            case JsonValue leftValue when right is JsonValue rightValue:
                if (leftValue.TryGetValue<double>(out var leftNumber) && rightValue.TryGetValue<double>(out var rightNumber))
                {
                    return leftNumber == rightNumber;
                }
                return leftValue.ToJsonString() == rightValue.ToJsonString();
            default:
                return false;
        }
    }
}
